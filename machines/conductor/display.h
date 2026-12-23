#pragma once
#include <opxy/ui/PageHeader.hpp>

namespace fmconductor {
// Matches resources.display in definition.json: paths, points, nodes, texts, palette.
using Frame = opxy::draw::Frame<0, 0, 234, 32, 16>;
struct DisplayState {
    opxy::draw::PageHeader header;
    opxy::u16 glow[8];  // each lane's light, Q10: full when it plays, then fading
};
}
