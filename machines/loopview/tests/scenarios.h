// Looper 004b host scenarios: mirror words for each screen state, following the
// approved mockup's timeline (looper-mockups/make_mockups.py, loops_at): 150 BPM, L1
// armed then recording 2 bars then playing and overdubbing, L2 a 4-bar loop playing,
// L3 an 8-bar loop muted, L4 empty (next take 2 bars). Shared by tests/sound.cpp and
// the render tool (../tools/dump_frames.cpp).
#pragma once
#include <opxy/looper_mirror.hpp>
#include <opxy/types.hpp>

namespace scenarios {
namespace m = opxy::looper_mirror;
const opxy::u32 bar_frames = 70560;  // 1.6 s at 44.1 kHz: one bar at 150 BPM
struct Loop { const char* kind; opxy::u32 bars; double pos; double prog; bool waiting; };
inline double wrap(double x) { return x - static_cast<double>(static_cast<long>(x)); }
inline void words_for(opxy::u32* w, const Loop* loops, bool playing, opxy::u32 selected, opxy::u32 bar, opxy::u32 block) {
    w[0] = block;
    w[1] = m::head_word(playing, selected, 1500, bar);
    for (opxy::u32 i = 0; i < 4; ++i) {
        const Loop& l = loops[i];
        const opxy::u32 len = l.bars * bar_frames;
        opxy::u32 word = 0, at = 0, length = 0;
        const char k = l.kind[0], k2 = l.kind[1];
        if (k == 'e') word = m::slot_word(m::kEmpty, m::kStop, false, false, 0, 0, l.bars);
        else if (k == 'a') word = m::slot_word(m::kArmed, m::kStop, false, l.waiting, 0, l.bars, l.bars);
        else if (k == 'r') { word = m::slot_word(m::kRec, m::kStop, false, l.waiting, 0, l.bars, l.bars);
                             at = static_cast<opxy::u32>(l.prog * len); length = len; }
        else {
            const opxy::u32 mode = k == 'p' ? m::kPlay : k == 'd' ? m::kDub : m::kStop;
            const bool will = k == 's' && k2 == 't';  // "stop": stopped by the transport; "muted": not
            word = m::slot_word(m::kLoop, mode, will || mode != m::kStop, false, l.bars, l.bars, l.bars);
            at = static_cast<opxy::u32>(l.pos * len); length = len;
        }
        w[2 + 3 * i] = word; w[3 + 3 * i] = at; w[4 + 3 * i] = length;
    }
}
// The mockup's loops at time t (in bars).
inline void mockup(opxy::u32* w, double t, opxy::u32 block) {
    Loop loops[4];
    if (t < 1) loops[0] = Loop{"armed", 2, 0, 0, false};
    else if (t < 3) loops[0] = Loop{"rec", 2, (t - 1) / 2, (t - 1) / 2, false};
    else loops[0] = Loop{(t >= 5 && t < 7) ? "dub" : "play", 2, wrap((t - 3) / 2), 1, false};
    loops[1] = Loop{"play", 4, wrap((t + 1.3) / 4), 1, false};
    loops[2] = Loop{"muted", 8, wrap((t + 5.0) / 8), 1, false};
    loops[3] = Loop{"empty", 2, 0, 0, false};
    words_for(w, loops, true, 0, 100 + static_cast<opxy::u32>(t), block);
}
}
