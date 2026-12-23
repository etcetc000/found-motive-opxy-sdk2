#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/ui/AudioSnapshot.hpp>

namespace loopview {
struct Voice { opxy::u32 unused; };
struct Shared {};
// The track stage's state, one per instrument track: nothing kept.
struct TrackState { opxy::u32 unused; };
}
