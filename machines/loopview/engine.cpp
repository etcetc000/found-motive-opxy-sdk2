// Looper screen (Found Motive, private test 004a, 004d diagnostics). Makes no sound. Its track stage
// runs every block on the track holding it (tailFrames "unbounded"), even with no
// notes, and copies the Aux 5 looper's state mirror (opxy/looper_mirror.hpp, written
// by the looper extension on this same audio board) to the machine's audio snapshot
// words, which the SDK carries to the screen board (docs/display.md, Audio snapshots).
#include "core.h"
#include <opxy/looper_mirror.hpp>

namespace loopview {
inline void initialize(Voice& voice, Shared&, opxy::u32) { voice.unused = 0; }
inline void start(Voice& voice, Shared&, opxy::u32) { voice.unused = 0; }
inline void destroy(Voice&, Shared&, opxy::u32) {}

// Silence: a note on this track plays nothing.
inline void render(Voice&, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters, opxy::Pitch, const opxy::AudioContext&) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
}

inline void track_reset(TrackState& state, Shared&, opxy::u32) { state.unused = 0; }
// The sum is left as it is (silent: the voices write zeros).
// 004d: word 14 is this stage's own block count and word 15 a fixed mark, so the screen
// can tell "the stage runs but sees no looper" from "nothing arrives".
inline void track_process(TrackState& state, Shared&, opxy::u32, opxy::Output,
                          opxy::Parameters, opxy::u32, const opxy::AudioContext& audio) {
    const volatile opxy::u32* w = opxy::looper_mirror::mirror();
    for (opxy::u32 i = 0; i < opxy::looper_mirror::words; ++i) audio.publish_word(i, w[i]);
    state.unused += 1u;
    if (!state.unused) state.unused = 1u;
    audio.publish_word(opxy::looper_mirror::words, state.unused);
    audio.publish_word(opxy::looper_mirror::words + 1, opxy::looper_mirror::kStageMark);
}
}
