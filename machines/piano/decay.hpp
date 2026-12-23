#pragma once
#include <opxy/core/Types.hpp>
// Per-block decay rate in Q31 for T60 from 0.4 s to 14 s, 17 points. MIT,
// copyright 2026 Open-XY contributors.
namespace piano {
static const opxy::i32 kRate[17] = {53760134, 43048309, 34470838, 27602447, 22102598, 17698606, 14172120, 11348294, 9087121, 7276492, 5826635, 4665665, 3736021, 2991610, 2395525, 1918211, 1536003};
}
