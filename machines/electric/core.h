#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/time/Transport.hpp>

namespace electric {
// One sounding string (kit 030): a plucked delay loop (Karplus-Strong) read
// with a linear fractional delay and a one-pole loop low-pass, excited by a
// short coloured noise burst, heard through a pickup.
const opxy::u32 kLine = 1024, kLineMask = kLine - 1u;  // down to about 44 Hz
struct Slot {
    opxy::i32 period;      // loop length, Q8 samples (the tuned pitch)
    opxy::i32 target;      // lead mode: the period it glides to
    opxy::i32 feedback;    // loop gain per pass, Q16
    opxy::i32 loop_c;      // loop low-pass coefficient, Q15
    opxy::i32 low;         // loop low-pass state
    opxy::i32 gain;        // Q15
    opxy::i32 fade;        // per-sample gain drop once replaced, 0 while ringing
    opxy::u32 delay;       // samples until the string sounds (strum spread)
    opxy::u32 kill;        // samples until the fade starts
    opxy::i32 damp;        // per-block gain factor, Q15 (32767 rings freely)
    opxy::i32 exc_left, exc_amp, exc_low, exc_c;  // the pick: samples left, level, colour
    opxy::u32 write, quiet;  // write index; blocks the loop has been near silent
    opxy::i16 line[kLine];
};
const opxy::u32 kSlots = 6, kStrings = 6, kCombA = 1117, kCombB = 1491, kDiffuse = 337;
struct Voice {
    opxy::u32 clock_ticks, clock_frac, cycle_base;
    opxy::i32 next_time, next_cycle, last_time;
    opxy::u32 event, last_event, pattern, chord, mode, key, light;  // light: register, 0 low, 1 middle, 2 high
    opxy::u32 started, bpm_x10, advance, strums, noise, has_chord;
    Slot slots[kSlots];
    opxy::i32 on_string[kStrings];  // slot sounding on each string, -1 none
    opxy::i32 chuck, chuck_lp, chuck_bp;  // pick and palm noise
    opxy::i32 tone_g, tone_low, tone_boost, hp;
    opxy::i32 cab_a, cab_b;               // the speaker cabinet, two one-poles
    opxy::i32 room_lpa, room_lpb;
    opxy::u32 room_i, room_j, room_k, live, wow;
    opxy::i32 walk, dyn;
    opxy::u32 finger, picking, riff;
    opxy::u32 me, nstring, nserial, nmidi;
    opxy::u32 last_input, held;            // lead: the last pitch seen, blocks held
    opxy::u32 vib_phase;
    opxy::i32 bend;                        // lead: Q16 ratio offset from vibrato
    opxy::i16 comb_a[kCombA], comb_b[kCombB], diffuse[kDiffuse];
};
struct Shared {
    opxy::u32 owner[kStrings], serial[kStrings];
    opxy::u32 last_midi, last_string, count, struck;
    opxy::u32 leader, clock, clock_ok;
};
}
