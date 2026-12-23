#pragma once
#include <opxy/ui/AudioTransport.hpp>
#include <opxy/ui/MachineScreen.hpp>
#include "mirror.hpp"
#include "layout.h"

namespace loopview {
// Matches resources.display in definition.json: no mutable paths, 305 nodes (76 per
// ring and the selected loop's marker), eleven text slots (004d: two diagnostic lines), two palette entries. A display
// taking audio snapshots is drawn by the SDK's extended renderer, so its frame is an
// ExtendedFrame, as in 004a; no extended feature is used (no paths, affine nodes,
// curves or rgba): its nodes and texts are a plain Frame's.
using Frame = opxy::draw::ExtendedFrame<0, 0, layout::nodes, layout::texts, 2, false>;
struct DisplayState {
    opxy::u32 words[opxy::looper_mirror::snapshot_words];  // the last snapshot
    opxy::u32 seen;      // 1 once a snapshot came
    opxy::u32 last;      // word 0 of the last snapshot
    opxy::u32 still_q10; // seconds (Q10) since word 0 last moved
    opxy::u32 frames;
    opxy::u32 bar;       // the looper's bar counter when it last changed (004b)
    opxy::u32 since_bar_q10;  // seconds (Q10) since then: the armed outline's beat blink
    // 004d diagnostics and the card route.
    opxy::u32 arrivals;       // frames whose snapshot differed from the one before
    opxy::u32 gui_last;       // word 0 of the screen board's copy (card route)
    opxy::u32 gui_still_q10;  // seconds (Q10) since it last moved
    opxy::u32 source;         // 0 none, 1 fast (audio snapshot), 2 card
};
}
