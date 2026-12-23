#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/time/Transport.hpp>

namespace guitar {
// One sounding string: position and step in Q16 frames. A note starts on its
// 32 kHz head and moves to its 24 kHz body after 64 ms.
struct Slot {
    opxy::u32 pos, step, end, offset;  // current segment
    opxy::u32 body, body_end, note;  // note: index into kNotes (tail lookup)
    opxy::u32 shift;   // read index = pos >> shift: 16, or 17 on the half-rate tail
    opxy::i32 gain;    // Q15
    opxy::i32 fade;    // per-sample gain drop once replaced or released, 0 while ringing
    opxy::u32 delay;   // samples until the string sounds (strum spread)
    opxy::u32 kill;    // samples until the fade starts (the next note on this string)
    opxy::i32 damp;    // per-block gain factor, Q15 (32767 rings freely)
    opxy::u32 base_step;
    opxy::i32 lp, bright;  // per-note brightness: one-pole low-pass state and coefficient (Q15)
    opxy::i32 bright_to, bright_step;  // the onset opens from darker up to `bright`, per block
    opxy::i32 env, env_step;  // attack ramp (Q15), 32767 once open
};
const opxy::u32 kSlots = 12, kStrings = 6, kCombA = 1117, kCombB = 1491, kDiffuse = 337;
struct Voice {
    opxy::u32 clock_ticks, clock_frac, cycle_base;
    opxy::i32 next_time, next_cycle, last_time;
    opxy::u32 event, last_event, pattern, chord, mode, key, light;  // light: register, 0 low, 1 middle, 2 high
    opxy::u32 started, bpm_x10, advance, strums, noise, has_chord;
    Slot slots[kSlots];
    opxy::i32 on_string[kStrings];  // slot sounding on each string, -1 none
    opxy::i32 chuck, chuck_lp, chuck_bp;  // muted-chuck noise burst
    opxy::i32 tone_g, tone_low, tone_boost, hp;
    opxy::i32 room_lpa, room_lpb;
    opxy::u32 room_i, room_j, room_k, live, wow;
    opxy::i32 walk, dyn;  // human feel: smooth timing push/pull and slow dynamic drift
    opxy::u32 finger, picking;  // Touch in its Finger half; a fingerpicking pattern
    opxy::u32 me, nstring, nserial, nmidi;  // Notes mode: this voice's owner, string and that string's claim
    opxy::i16 comb_a[kCombA], comb_b[kCombB], diffuse[kDiffuse];
};
// Notes mode: which voice holds each string, and a claim count per string, so a
// new note on a string another voice is ringing fades that voice's note out.
struct Shared {
    opxy::u32 owner[kStrings], serial[kStrings];
    opxy::u32 last_midi, last_string, count, struck;  // struck: the newest pattern step played (absolute tick + 1), 0 none
    // The pattern clock is shared: the newest key's voice leads it, and a new key
    // (legato, a new voice, or a quick re-press) picks the pattern up where it is.
    opxy::u32 leader, clock, clock_ok;
};
}
