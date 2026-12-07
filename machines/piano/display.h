#pragma once
#include <opxy/draw.hpp>

namespace piano {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
// Paths 0..3 are eight strings in pairs; nodes 4..11 the hammers under them.
using Frame = opxy::draw::Frame<4, 32, 12, 0, 6>;
struct DisplayState {
    opxy::draw::NoteTracker notes;  // held-note and release events
    opxy::u32 serial, track, initialized;
    opxy::u32 key;                  // string geometry key
    opxy::u32 next;                 // the next hammer to fall
    opxy::u32 beat;                 // chorus beating turn, tenths of a degree
    opxy::i32 amp[8];               // Q10 swing of each string
    opxy::u32 phase[8];             // vibration phase, tenths of a degree
    opxy::i32 hit[8];               // hammer lift, Q10 of full
};
static_assert(sizeof(DisplayState) == 136, "piano display state");
}
