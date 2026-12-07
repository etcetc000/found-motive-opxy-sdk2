#pragma once
#include <opxy/draw.hpp>

namespace phase {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
// Path 0 is the live trace, paths 1 and 2 its fading afterglow, nodes 3..8 the
// bright beam heads running along it.
using Frame = opxy::draw::Frame<3, 64, 9, 0, 6>;
struct DisplayState {
    opxy::draw::NoteTracker notes;  // held-note and release events
    opxy::u32 serial, track, initialized;
    opxy::u32 key;                  // trace geometry key
    opxy::i32 pulse;                // note swell, Q10
    opxy::i32 glow;                 // held brightness, Q10
    opxy::u32 turn;                 // phase drift, tenths of a degree
    opxy::u32 run;                  // beam position, tenths of a degree
    opxy::u32 lag[2];               // afterglow phases
};
static_assert(sizeof(DisplayState) == 56, "phase display state");
}
