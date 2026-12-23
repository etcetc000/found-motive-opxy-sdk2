#pragma once
#include <opxy/effect/Effect.hpp>

namespace tapelite {
// One captured loop: where it starts in the ring, how long it is, where the
// read head is and how loud the current repeat is.
struct Loop {
    opxy::u32 start;      // ring slot where the loop begins
    opxy::u32 length;     // loop length in samples, 0 when empty
    opxy::u32 position;   // read position inside the loop
    opxy::u32 wrapped;    // 1 after the first pass: the seam crossfade is ready
    opxy::i32 gain;       // repeat level, Q31
    opxy::i32 tail_gain;  // level of the pass that just ended
};
// Rhythmic tape latch. The 32-bit full-rate audio lives in the send scratch
// buffer; this state only holds heads and counters.
struct State {
    opxy::u32 write;      // next ring slot to write
    opxy::u32 written;    // slots written since initialize (capped)
    opxy::u32 fresh;      // slots written since recording last resumed
    Loop loop;            // the loop that is playing
    Loop old;             // the loop being faded out after a recapture
    opxy::u32 old_fade;   // samples left in that fade
    opxy::u32 postroll;   // full-rate samples still recorded after a capture
    opxy::u32 latched;    // 1 while the loop plays
    opxy::u32 step;       // pattern step 0..7
    opxy::u32 clock;      // free-running samples into the step when stopped
    opxy::u32 pattern_prev;
    opxy::i32 mix;        // 0 live .. kMax loop
    opxy::i32 level;
};
void initialize(State& state);
void process(State& state, opxy::Buffer buffer, const opxy::Transport& transport,
             opxy::Channel left, opxy::Channel right, opxy::Parameters parameters);
}
