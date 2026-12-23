#pragma once
#include <opxy/hardware/AudioFormat.hpp>

namespace phase {
// One mono voice. Storage starts zeroed. The smoothed words glide toward the
// knobs so a turn does not click.
struct Voice {
    opxy::u32 phase;
    opxy::i32 drive;
    opxy::i32 bend;
    opxy::i32 level;
    opxy::i32 color;
};
struct Shared {};
}
