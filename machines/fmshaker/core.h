#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/time/Transport.hpp>

namespace fmshaker {
// One mono voice: a tempo-locked stroke pattern driving a PhISEM-style bead
// model (stochastic collisions into two resonators). Storage starts zeroed.
struct Voice {
    // Pattern clock, in 96-per-quarter ticks plus a Q16 fraction.
    opxy::u32 clock_ticks;
    opxy::u32 clock_frac;
    opxy::u32 cycle_base;   // tick where the current pattern cycle began
    opxy::i32 next_time;    // next hit, Q16 ticks from cycle_base (jitter included)
    opxy::u32 event;        // index of the next hit in the pattern
    opxy::i32 next_cycle;   // start of the next hit's cycle, Q16 ticks from cycle_base
    opxy::u32 pattern;      // 0..11, from the note
    opxy::i32 octave;       // octaves from the fourth (C4..B4)
    opxy::u32 started;      // 0 until the first block of a note
    opxy::u32 bpm_x10;      // tempo of the last block
    opxy::u32 advance;      // Q16 ticks per block at that tempo
    // Bead model.
    opxy::u32 noise;        // xorshift state for the noise and per-hit dice
    opxy::u32 dice;         // LCG for collisions
    opxy::i32 energy;       // shake energy, Q31
    opxy::i32 inject;       // energy added per sample while a stroke builds
    opxy::i32 inject_left;  // samples left in that build
    opxy::i32 sound;        // collision sound level, Q31
    opxy::i32 gain;         // collision gain this stroke, Q31
    opxy::u32 threshold;    // collision probability, 16 bit
    opxy::i32 a1[2], a2[2], y1[2], y2[2];  // resonators, Q31 (a1 is r cos w / 2)
    opxy::i32 mix2;         // second resonator mix, Q31
    opxy::i32 level;        // smoothed output level, Q31
    opxy::u32 hits;         // strokes played this note
    opxy::i32 xprev;        // last bead noise sample (kit 020 top-end zero)
    opxy::i32 lp, lp2;      // top-end smoothing lowpass states (kit 020)
};
struct Shared {};
}
