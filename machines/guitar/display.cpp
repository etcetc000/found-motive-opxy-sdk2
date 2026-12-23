#include "display.h"

// Guitar screen (kit 018): a close look over the sound hole. Six strings run
// from the fret to the bridge across the rosette. A chord strums them one by
// one, down then up on alternate strums, at the speed Strum sets, and each
// string swings at its own rate, wider on the bass side, then rings out. In
// Notes mode each key plucks one string, taking turns like the round robin.
// The pick follows the strum across the strings; Touch turns it into a
// fingertip. Every start sends a ring out of the sound hole. A held chord keeps
// the strings shimmering. Page 1 headers name the Key (with "m" for the minor
// modes), the Mode and the Pattern. Reduced motion keeps everything still.
// Inspired by the animated screens of Max Mockett's OP-XY machines; drawn new.
// MIT, copyright 2026 Open-XY contributors.
namespace guitar {
namespace {
using namespace opxy::draw;
using opxy::i32;
using opxy::u32;
i32 frac10(i32 q31) { return q31 < 0 ? 0 : q31 >> 21; }
u32 step_of(i32 q31, u32 count) {
    const u32 s = ((q31 < 0 ? 0u : u32(q31) >> 16) * count) >> 15;
    return s < count ? s : count - 1u;
}
const char* const kModeText[7] = {"major", "minor", "maj7", "min7", "maj add", "min add", "notes"};
const char* const kKeyText[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
const char* const kPatternText[30] = {"folk 8", "pop 4a", "ballad", "pop 4b", "island", "pop 4c", "neosoul", "pop 3a", "regton", "pop 3b", "waltz", "rock 4a", "pop 16", "rock 4b", "slowarp", "rock 4c", "muted", "rock 3a", "single", "rock 3b", "travis", "alt 4a", "arp bal", "alt 4b", "roll", "alt 4c", "p-i-m-a", "alt 3a", "slowpik", "alt 3b"};
void headers(Frame& frame, const opxy::SynthScreenInput& input) {
    const u32 mode = step_of(input.slots()[1], 7);
    char key[4] = {0, 0, 0, 0};
    const char* name = kKeyText[step_of(input.slots()[0], 12)];
    u32 n = 0;
    while (name[n] && n < 2) { key[n] = name[n]; ++n; }
    if ((mode & 1u) && mode < 6u) key[n] = 'm';
    for (u32 i = 0; i < 4; ++i) {
        const u32 shown = input.shown(i);
        header(frame, i, shown == 0u ? key : shown == 1u ? kModeText[mode]
                       : shown == 2u ? kPatternText[step_of(input.slots()[2], 30)]
                       : shown == 4u ? (input.slots()[4] < 1073741824 ? "finger" : "pick") : "");
    }
}
// String rows in path units (the paths are drawn at scale 2, so 2 px a unit),
// treble at the top. Each string's rate, tenths of a degree a second.
const signed char kRow[6] = {-15, -9, -3, 3, 9, 15};
const short kRate[6] = {1900, 1700, 1500, 1330, 1170, 1030};
const short kReach[6] = {3, 3, 4, 4, 5, 6};  // widest swing, path units
// The Notes mode string order: no string twice in a row.
const unsigned char kOrder[6] = {2, 4, 1, 3, 5, 0};
// A pair of strings as one closed loop: string a left to right, then string b
// back; the ends are hidden under the fret and the bridge.
void pair(Frame::path_type& path, const DisplayState& s, u32 a, bool still) {
    for (u32 k = 0; k < 2; ++k) {
        const u32 str = a + k;
        const i32 swing = still ? 0 : s.amp[str] * kReach[str] * sine(i32(s.phase[str])) >> 10;  // Q10 units
        for (u32 i = 0; i < 16; ++i) {
            const u32 j = k ? 15 - i : i;
            const i32 x = -64 + i32(j) * 128 / 15;
            const i32 bow = swing * sine(i32(j) * 1800 / 15) >> 10;  // zero at fret and bridge
            path.points[k * 16 + i].x = x * unit;
            path.points[k * 16 + i].y = clamp(kRow[str] * unit + bow, -63 * unit, 63 * unit);
        }
    }
}
// The pick, a rounded triangle, or with Touch on finger a soft round tip.
void pick(Frame::path_type& path, bool finger) {
    for (u32 i = 0; i < 32; ++i) {
        const i32 a = i32(i) * 3600 / 32;
        const i32 r = finger ? 7 * unit : 8 * unit + sine(a * 3 + 900);
        const i32 sx = finger ? r * 13 / 10 : r;
        path.points[i].x = (sx >> 5) * sine(a + 900) >> 5;
        path.points[i].y = (r >> 5) * sine(a) >> 5;
    }
}
}

inline void display_reset(DisplayState& state) {
    state.track = state.initialized = state.serial = 0;
    state.key = 1;
    state.next = 0;
    state.down = 1;
    state.clock = 4096;
    for (u32 i = 0; i < 6; ++i) { state.amp[i] = 0; state.phase[i] = i * 600u; state.wait[i] = -1; }
    for (u32 i = 0; i < 4; ++i) state.ring[i] = 1024;
}

// Always inlined: a stand-alone copy would land in a COMDAT group, which the kit linker refuses.
[[gnu::always_inline]] inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    const i32 elapsed = clamp(input.elapsed(), 0, 102);
    if (!state.initialized || state.track != input.track().firmwareIndex()) {
        for (u32 i = 0; i < 6; ++i) { state.amp[i] = 0; state.wait[i] = -1; }
        for (u32 i = 0; i < 4; ++i) state.ring[i] = 1024;
        state.serial = input.noteSerial();
    }
    state.initialized = 1;
    state.track = input.track().firmwareIndex();
    const bool held = input.heldNotes().valueOr(0u) != 0;
    const bool still = input.reducedMotion() != 0;
    const bool notes = step_of(input.slots()[1], 7) == 6u;
    const bool finger = input.slots()[4] < 1073741824;
    // Strum: 4 to 40 ms between strings; Human loosens the spacing.
    const i32 gap = 4 + frac10(input.slots()[7]) * 36 / 1024;
    const i32 loose = frac10(input.slots()[3]);
    if (input.noteSerial() != state.serial) {
        state.serial = input.noteSerial();
        if (notes) {
            const u32 str = kOrder[state.next % 6u];
            state.wait[str] = 0;
        } else {
            state.down ^= 1u;
            for (u32 i = 0; i < 6; ++i) {
                const u32 order = state.down ? 5u - i : i;  // a down strum starts at the bass
                const i32 jitter = (i32((state.serial * 7u + i * 13u) % 9u) - 4) * loose >> 10;
                state.wait[order] = clamp(i32(i) * (gap + jitter) * 1024 / 1000, 0, 1024);
            }
        }
        state.clock = 0;
        state.ring[state.next % 4u] = 0;
        state.next = state.next + 1u;
    }
    if (!still) {
        state.clock = clamp(state.clock + elapsed, 0, 4096);
        for (u32 i = 0; i < 6; ++i) {
            if (state.wait[i] >= 0) {
                state.wait[i] -= elapsed;
                if (state.wait[i] < 0) { state.amp[i] = 1024; state.wait[i] = -1; }
            }
            state.phase[i] = (state.phase[i] + u32(elapsed) * u32(kRate[i]) * 10u / 1024u) % 3600u;
            // Rings out in about a second and a half, bass strings longer.
            state.amp[i] = clamp(state.amp[i] - (state.amp[i] * elapsed * (6 - i32(i) / 2) >> 12) - (elapsed >> 4), 0, 1024);
            if (held && !notes && state.amp[i] < 260) state.amp[i] = 260;
        }
        for (u32 i = 0; i < 4; ++i) state.ring[i] = clamp(state.ring[i] + elapsed * 3 / 2, 0, 1024);
    } else {
        for (u32 i = 0; i < 6; ++i) { state.amp[i] = 0; state.wait[i] = -1; }
        for (u32 i = 0; i < 4; ++i) state.ring[i] = 1024;
    }
    for (u32 p = 0; p < 3; ++p) pair(frame.paths[p], state, p * 2, still);
    pick(frame.paths[3], finger);
    state.key = state.key + 1u ? state.key + 1u : 1u;
    for (u32 p = 0; p < 4; ++p) frame.paths[p].key = state.key;
    place(frame, 0, 240 * unit, 128 * unit, 2 * unit, 2, Paint::stroke);
    place(frame, 1, 240 * unit, 128 * unit, 2 * unit, 0, Paint::stroke);
    place(frame, 2, 240 * unit, 128 * unit, 2 * unit, 3, Paint::stroke);
    // The pick rests above the strings, sweeps across them through a strum
    // (about a quarter second at the slowest) and drifts back.
    const i32 sweep_time = gap * 6 * 1024 / 1000 + 40;
    i32 t = still ? 1024 : clamp(state.clock * 1024 / sweep_time, 0, 1024);
    i32 travel = t < 1024 ? t : clamp(1024 - (state.clock - sweep_time) * 2, 0, 1024);
    if (notes) travel = t < 1024 ? 512 : travel / 2;
    const i32 from = state.down ? 166 : 90, to = state.down ? 90 : 166;
    const i32 y = travel ? from + (to - from) * t / 1024 : 76;
    const i32 py = (travel ? y : 76) * unit;
    const i32 px = (296 + (travel >> 7)) * unit;
    place(frame, 3, px, py, unit, finger ? 2 : 3, Paint::stroke);
    turn(frame, 3, rotation(still ? 300 : 300 + (state.down ? -1 : 1) * (travel >> 3)));
    for (u32 i = 0; i < 4; ++i) {
        const i32 age = state.ring[i];
        if (age >= 1024) { hide(frame, 4 + i); continue; }
        place(frame, 4 + i, 200 * unit, 128 * unit, unit + age, age < 300 ? 0 : age < 600 ? 1 : age < 850 ? 4 : 5, Paint::stroke);
    }
    headers(frame, input);
}
}
