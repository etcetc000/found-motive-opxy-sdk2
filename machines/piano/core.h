#pragma once
#include <opxy/hardware/AudioFormat.hpp>

namespace piano {
// One mono voice: six modal partials on two slightly detuned strings, plus a
// short hammer noise. Storage starts zeroed.
struct Voice {
    opxy::u32 phase_a[6];
    opxy::u32 phase_b[6];
    opxy::i32 env_a[6];
    opxy::i32 env_b[6];
    opxy::u32 noise;
    opxy::i32 hammer;
    opxy::i32 lowpass;
    opxy::i32 level;
    opxy::i32 chorus;
    opxy::u32 struck;
};
struct Shared {};
}
