#pragma once
#include <opxy/hardware/AudioFormat.hpp>

namespace fmchoir {
const opxy::u32 kSingers = 8;  // singers one voice can carry: its lead plus fill
const opxy::u32 kRoom = 256;   // short room delay, samples
// One singer: a glottal source through a parallel formant bank.
struct Singer {
    opxy::u8 on;           // 1 singing, 2 fading out
    opxy::u8 type;         // 0..7, bass to soprano
    opxy::u8 consonant;    // 0 none, 1 m, 2 n, 3 l, 4 d, 5 t
    opxy::u8 tuned_midi;   // 0..127, or 255 after a new onset
    opxy::u16 tuned_hz;
    opxy::u16 tuned_opening;
    opxy::u32 phase;       // glottal phase
    opxy::u32 increment;   // this block's phase step
    opxy::i32 interval;    // cents from the played note (fill singers double it)
    opxy::i32 detune;      // cents, fixed per onset
    opxy::u32 vib_phase;   // vibrato LFO phase, 2^32 per cycle
    opxy::u32 vib_step;    // per block
    opxy::i32 drift;       // slow pitch wander, cents Q8
    opxy::i32 shimmer;     // this period's amplitude, Q15
    opxy::u32 jitter;      // this period's step multiplier, Q16
    opxy::i32 vowel;       // picked vowel position, 0..4096 (a e i o u)
    opxy::i32 delay;       // samples before it starts
    opxy::i32 age;         // samples sung
    opxy::i32 gain;        // fade, Q15 (rises at onset, falls when dropped)
    opxy::i32 burst;       // noise burst left, samples
    opxy::i32 a1[4], a2[4], g[4], y1[4], y2[4];
    opxy::i32 tilt;        // source lowpass state
};
struct Voice {
    opxy::u32 started;
    opxy::u32 note;        // MIDI note of the played key
    opxy::u32 noise;       // xorshift
    opxy::i32 level;       // smoothed level, Q31
    opxy::i32 body1, body2;  // wooden body resonance state
    opxy::i32 air;           // output lowpass state (kit 012)
    opxy::u32 write;       // room delay write index
    opxy::i32 room[kRoom];
    Singer singer[kSingers];
};
// Shared by every voice: who is singing, for spreading chords over the choir
// and filling it out, and a running seed so no two onsets pick alike.
struct Shared {
    opxy::u32 tick;          // counts render calls
    opxy::u32 owner[16];     // owners lately rendered (0 free); owners are stock voice ids
    opxy::u32 seen[16];      // tick each last rendered
    opxy::u32 load[16];      // singers each carries, fading ones included
    opxy::u32 used[8];       // onset stamp each singer type was last given
    opxy::u32 stamp;
    opxy::u32 seed;
    opxy::u32 last_pick[8];  // vowel and consonant last picked per singer type
};
}
