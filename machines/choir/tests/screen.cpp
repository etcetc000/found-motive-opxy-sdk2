#include "../display.cpp"
#include <cstdio>

// Singers rest unlit, one lights per held note (more with Fill, up to eight),
// mouths take the vowel's shape and flutter with Vibrato, everyone settles
// after release, frames stay valid at every extreme, reduced motion holds still.
static int fail(const char* m) { std::printf("FAIL %s\n", m); return 1; }
static int lit_count(const fmchoir::DisplayState& s) { int n = 0; for (int i = 0; i < 8; ++i) n += s.lit[i] > 900; return n; }
int main() {
    using opxy::draw::unit;
    fmchoir::DisplayState state{};
    fmchoir::Frame frame{};
    opxy::draw::Input input{};
    const opxy::SynthScreenInput screen{input, false, {}, {}, {}};
    input.elapsed = 20;
    fmchoir::display_reset(state);
    fmchoir::display(state, screen, frame);
    if (!opxy::draw::valid(frame) || lit_count(state)) return fail("rest frame");
    input.note_serial = 3; input.held_notes = 3;
    for (int i = 0; i < 20; ++i) fmchoir::display(state, screen, frame);
    if (lit_count(state) != 3) return fail("three notes light three");
    input.slots[4] = 858993459;  // Fill 0.4: three keys sing five, as in the engine
    for (int i = 0; i < 20; ++i) fmchoir::display(state, screen, frame);
    if (lit_count(state) != 5) return fail("fill lights five");
    input.slots[4] = 2147483647;
    for (int i = 0; i < 20; ++i) fmchoir::display(state, screen, frame);
    if (lit_count(state) != 8) return fail("full fill lights eight");
    // Vowel a: round mouth open, wide hidden; vowel i: wide open, round hidden.
    input.slots[2] = 0;
    fmchoir::display(state, screen, frame);
    if (frame.nodes[17 + 3].x == opxy::draw::hidden_x * unit || frame.nodes[9 + 3].x != opxy::draw::hidden_x * unit) return fail("a is round");
    input.slots[2] = 1 << 30;  // i
    fmchoir::display(state, screen, frame);
    if (frame.nodes[9 + 3].x == opxy::draw::hidden_x * unit || frame.nodes[17 + 3].x != opxy::draw::hidden_x * unit) return fail("i is wide");
    input.slots[0] = 2147483647;
    opxy::i32 lo = 1 << 30, hi = 0;
    for (int i = 0; i < 30; ++i) {
        fmchoir::display(state, screen, frame);
        if (!opxy::draw::valid(frame)) return fail("singing frame");
        if (frame.nodes[12].scale < lo) lo = frame.nodes[12].scale;
        if (frame.nodes[12].scale > hi) hi = frame.nodes[12].scale;
    }
    if (hi - lo < 80) return fail("vibrato flutter");
    input.held_notes = 0;
    for (int i = 0; i < 40; ++i) fmchoir::display(state, screen, frame);
    if (lit_count(state) || state.lit[3]) return fail("settles");
    for (int k = 0; k < 64; ++k) {
        for (int j = 0; j < 8; ++j) input.slots[j] = (k >> (j % 6) & 1) ? 2147483647 : 0;
        input.held_notes = (k & 1) ? 8 : (k & 4) ? opxy::draw::notes_unavailable : 0;
        input.elapsed = (k & 2) ? 102 : 1;
        fmchoir::display(state, screen, frame);
        if (!opxy::draw::valid(frame)) return fail("extreme frame");
    }
    input.reduced_motion = 1; input.held_notes = 2; input.elapsed = 20; input.slots[4] = 0;
    fmchoir::display(state, screen, frame);
    const opxy::u32 phase = state.phase;
    const opxy::i32 y = frame.nodes[4].y;
    fmchoir::display(state, screen, frame);
    if (state.phase != phase || frame.nodes[4].y != y || lit_count(state) != 2 || !opxy::draw::valid(frame)) return fail("reduced motion");
    std::printf("choir screen ok (mouth flutter %d..%d)\n", lo, hi);
    return 0;
}
