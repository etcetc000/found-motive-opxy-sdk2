#pragma once
#include <opxy/effect/Effect.hpp>

namespace tapechar {
// Smoothed knobs, the write head, LFO phases and filter states. The stereo
// delay line (full 32-bit samples, one line per side) lives in the send scratch buffer. That
// buffer is never cleared, so `written` counts what this effect has stored
// since initialize and older reads are zero.
struct State {
    opxy::u32 write;
    opxy::u32 written;
    opxy::u32 wow_phase;
    opxy::u32 flutter_phase;
    opxy::u32 noise;
    opxy::i32 wow;
    opxy::i32 flutter;
    opxy::i32 drive;
    opxy::i32 dust;
    opxy::i32 color;
    opxy::i32 tone[2];
    opxy::i32 click;      // crackle impulse, decaying
    opxy::i32 crackle;    // crackle after a soft low pass
    opxy::i32 envelope;   // input level follower for the crackle
    opxy::u32 ready;
};
void initialize(State& state);
void process(State& state, opxy::Buffer buffer, opxy::Channel left, opxy::Channel right,
             opxy::Parameters parameters);
}
