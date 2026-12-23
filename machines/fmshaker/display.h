#pragma once
#include <opxy/ui/Drawing.hpp>

namespace fmshaker {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
// Path 0 is the shaker's shell; nodes 1..8 are the beads inside it.
using Frame = opxy::draw::Frame<1, 24, 9, 0, 4>;
struct DisplayState {
    opxy::draw::NoteTracker notes;  // held-note events
    opxy::u32 track;
    opxy::u32 initialized;
    opxy::u32 phase;      // shake phase, 3600 per back-and-forth
    opxy::i32 swing;      // shake depth, Q10 of full; rises while held, settles after
    opxy::u32 key;        // shell geometry key
    opxy::u32 material;   // the shell drawn last
    opxy::i32 bead[8];    // bead place along the shell, Q10 of its half length (-1024..1024)
};
static_assert(sizeof(DisplayState) == 72, "shaker display state");
}
