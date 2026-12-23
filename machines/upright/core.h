#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/time/Transport.hpp>

namespace upright {
// One voice: a plucked string (Karplus-Strong delay loop) with a finger
// excitation, finger noise and slides, plus the tempo-locked line player for
// pattern mode. Storage starts zeroed.
struct Voice {
    // Line clock, in 96-per-quarter ticks plus a Q16 fraction (as Shaker).
    opxy::u32 clock_ticks, clock_frac, cycle_base;
    opxy::i32 next_time;    // next note, Q16 ticks from cycle_base (feel included)
    opxy::u32 event;        // index of the next note in the line
    opxy::i32 next_cycle;   // start of the next note's cycle, Q16 ticks from cycle_base
    opxy::i32 off_time;     // when the sounding pattern note is muted, Q16 ticks (or -1)
    opxy::u32 line;         // 0..11, from the note name
    opxy::i32 octave;       // octaves from the fourth (C4..B4)
    opxy::u32 started, bpm_x10, advance, plucks, noise;
    opxy::i32 last_semis;   // last pattern pitch, semitones above A1
    opxy::u32 last_input;   // last pitch increment seen (play mode legato)
    // String: period in Q8 samples, now and target; glide coefficient (Q31).
    opxy::i32 period, target, glide;
    opxy::i32 feedback;     // loop gain, Q31
    opxy::i32 damp;         // loop lowpass coefficient, Q31
    opxy::i32 mute;         // 0 open, else the muted loop gain, Q31
    opxy::i32 lag;          // loop lowpass delay, Q8 samples
    opxy::i32 loop_low, dc_x, dc_y, body_low;
    opxy::u32 write;
    // Excitation: samples left, amplitude, noise colour, thump phase and step.
    opxy::i32 exc_left, exc_amp, exc_low, exc_color;
    opxy::u32 thump_phase, thump_inc;
    // Finger noise, a short high-passed click.
    opxy::i32 finger, finger_decay, finger_low;
    opxy::i32 level;
    opxy::i32 string[2048];
};
struct Shared {};
}
