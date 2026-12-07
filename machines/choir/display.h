#pragma once
#include <opxy/draw.hpp>

namespace choir {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
// Path 0 is the breath line over the choir; nodes 1..8 are the singers (bass at
// the left to soprano at the right), 9..16 their wide mouths, 17..24 their round mouths.
using Frame = opxy::draw::Frame<1, 32, 25, 0, 4>;
struct DisplayState {
    opxy::draw::NoteTracker notes;  // held-note events
    opxy::u32 track;
    opxy::u32 initialized;
    opxy::u32 phase;      // vibrato and breath motion, tenths of a degree
    opxy::u32 key;        // breath line geometry key
    opxy::i32 lit[8];     // each singer's light, Q10 (0 resting, 1024 singing)
};
static_assert(sizeof(DisplayState) == 64, "choir display state");
}
