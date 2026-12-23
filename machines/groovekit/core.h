#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/time/Transport.hpp>

namespace groovekit {
// One playing sample: position and step in Q16 frames of the 32 kHz bank.
struct Slot {
    opxy::u32 pos, step, end, offset;
    opxy::i32 gain;      // Q15
    opxy::i32 fade;      // per-sample gain drop once choked or stolen, 0 while playing
    opxy::u32 group;     // 0 none, 1 open hat (choked by closed and pedal hats)
    opxy::u32 age;       // blocks since struck (punch shaping)
};
const opxy::u32 kSlots = 8, kCombA = 1117, kCombB = 1491;
// One voice: a held key. In pattern mode a tempo-locked two-bar loop picked by
// the key; in one-shot mode a single drum hit picked by the key. Storage starts zeroed.
struct Voice {
    opxy::u32 clock_ticks, clock_frac, cycle_base;
    opxy::i32 next_time, next_cycle;
    opxy::u32 event, loop, style, oneshot, key;
    opxy::u32 started, bpm_x10, advance, hits, noise, rr;
    opxy::u32 choke_seen;   // shared closed-hat count when this voice last looked
    Slot slots[kSlots];
    opxy::u32 next_slot;
    opxy::i32 tone_g, tone_low, tone_boost, punch_decay, punch_boost;
    opxy::i32 room_g, room_lpa, room_lpb;
    opxy::u32 room_i, room_j, live;
    opxy::i16 comb_a[kCombA], comb_b[kCombB];
};
// Shared by every voice of the track: counts closed-hat hits so one-shot open
// hats on other keys choke.
struct Shared { opxy::u32 closed_hats; };
}
