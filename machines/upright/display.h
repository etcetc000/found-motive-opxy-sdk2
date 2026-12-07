#pragma once
#include <opxy/draw.hpp>

namespace upright {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
// Paths 0 and 1 are the four strings in pairs (E A, D G); node 2 the fingertip
// stopping the string; 3..5 the rings that spread from the bridge.
using Frame = opxy::draw::Frame<2, 32, 6, 0, 6>;
struct DisplayState {
    opxy::draw::NoteTracker notes;  // held-note events
    opxy::u32 track, initialized, serial;
    opxy::u32 key;          // path geometry key
    opxy::u32 next;         // next ring
    opxy::u32 pluck;        // the string the last note plucked
    opxy::i32 finger;       // fingertip height, Q10 px
    opxy::i32 target;       // where the fingertip is heading, Q10 px
    opxy::i32 amp[4];       // Q10 swing of each string
    opxy::u32 phase[4];     // vibration phase, tenths of a degree
    opxy::i32 ring[3];      // Q10 age of each ring (1024 = gone)
};
static_assert(sizeof(DisplayState) == 92, "upright display state");
}
