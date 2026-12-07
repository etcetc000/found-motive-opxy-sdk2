#pragma once
#include <opxy/draw.hpp>

namespace groovekit {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
// Path 0 is the drum head in the middle, path 1 the playhead hand; nodes 2..65
// are the 16 steps of the four part rings (Kick inside, then Snare, Hats, Perc).
using Frame = opxy::draw::Frame<2, 16, 66, 1, 6>;
struct DisplayState {
    opxy::draw::NoteTracker notes;  // held-note events
    opxy::u32 track, initialized, serial;
    opxy::u32 key;        // path geometry key
    opxy::i32 clock;      // ms into the bar, 0..1999
    opxy::u32 step;       // the step last played
    opxy::u32 running;    // the playhead is going round
    opxy::i32 energy;     // Q10 head wobble, rises on each hit
    opxy::u32 wobble;     // head ripple turn, tenths of a degree
    opxy::i32 flash[4];   // Q10 light of each part's last hit
    opxy::u32 lit[4];     // the step each part last hit on
};
static_assert(sizeof(DisplayState) == 84, "groovekit display state");
}
