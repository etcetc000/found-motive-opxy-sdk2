#pragma once
#include <opxy/draw.hpp>

namespace electric {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
// Paths 0..2 are the six strings in pairs (treble to bass), path 3 the pick
// (or fingertip); nodes 4..7 are the rings that spread from the sound hole.
using Frame = opxy::draw::Frame<4, 32, 8, 0, 6>;
struct DisplayState {
    opxy::draw::NoteTracker notes;  // held-note events
    opxy::u32 track, initialized, serial;
    opxy::u32 key;          // path geometry key
    opxy::u32 next;         // next ring, and the Notes mode string order
    opxy::u32 down;         // strum direction: 1 down, 0 up
    opxy::i32 clock;        // Q10 seconds since the last strum
    opxy::i32 amp[6];       // Q10 swing of each string
    opxy::u32 phase[6];     // each string's vibration phase, tenths of a degree
    opxy::i32 wait[6];      // Q10 seconds until the strum reaches each string
    opxy::i32 ring[4];      // Q10 age of each ring (1024 = gone)
};
static_assert(sizeof(DisplayState) == 132, "electric display state");
}
