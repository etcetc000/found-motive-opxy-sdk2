#pragma once
#include <opxy/core/Types.hpp>
// Six modal partials. Amplitudes sum to 0.4 of full scale, shaped by a hammer
// strike at one eighth of the string. MIT, copyright 2026 Open-XY contributors.
namespace piano {
static const unsigned kPartials = 6;
static const opxy::i32 kDark[kPartials] = {547513903, 166863944, 75972352, 38922391, 20130234, 9590632};
static const opxy::i32 kBright[kPartials] = {187784941, 185942689, 168665912, 140918207, 106503393, 69178314};
// Stiff-string stretch n * B * n^2 / 2 in Q16 of the fundamental increment (B = 0.0004).
static const opxy::u32 kStretch[kPartials] = {13, 105, 354, 839, 1638, 2831};
// Damping grows with the partial number: 1 + n^2 / 6 in Q8.
static const opxy::u32 kDampQ8[kPartials] = {298, 426, 640, 938, 1322, 1792};
}
