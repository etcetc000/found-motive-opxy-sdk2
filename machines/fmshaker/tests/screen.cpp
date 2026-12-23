#include "../display.cpp"
#include <cstdio>

// The shell rests still, shakes while a key is held (beads crossing to the far
// end at each turn), settles after release, follows Material and Grain, stays
// in bounds at every extreme and holds still under reduced motion.
static int fail(const char* m) { std::printf("FAIL %s\n", m); return 1; }
int main() {
    fmshaker::DisplayState state{};
    fmshaker::Frame frame{};
    opxy::draw::Input input{};
    const opxy::SynthScreenInput screen{input, false, {}, {}, {}};
    input.slots[5] = 1 << 30;
    input.elapsed = 20;
    fmshaker::display_reset(state);
    fmshaker::display(state, screen, frame);
    if (!opxy::draw::valid(frame)) return fail("rest frame");
    const opxy::i32 rest_x = frame.nodes[0].x;
    input.note_serial = 1; input.held_notes = 1;
    opxy::i32 lo = 1 << 30, hi = -(1 << 30), bead_lo = 1 << 30, bead_hi = -(1 << 30);
    for (int i = 0; i < 60; ++i) {
        fmshaker::display(state, screen, frame);
        if (!opxy::draw::valid(frame)) return fail("shaking frame");
        if (frame.nodes[0].x < lo) lo = frame.nodes[0].x;
        if (frame.nodes[0].x > hi) hi = frame.nodes[0].x;
        if (state.bead[0] < bead_lo) bead_lo = state.bead[0];
        if (state.bead[0] > bead_hi) bead_hi = state.bead[0];
    }
    if (hi - lo < 60 * opxy::draw::unit) return fail("shell shakes");
    if (bead_hi < 700 || bead_lo > -700) return fail("beads cross");
    input.held_notes = 0;
    for (int i = 0; i < 40; ++i) fmshaker::display(state, screen, frame);
    if (state.swing || frame.nodes[0].x != rest_x) return fail("settles");
    // Material redraws the shell; Grain sets the bead count.
    const opxy::u32 key = frame.paths[0].key;
    input.slots[4] = 2147483647;
    fmshaker::display(state, screen, frame);
    if (frame.paths[0].key == key || state.material != 4) return fail("material shell");
    input.slots[5] = 0;
    fmshaker::display(state, screen, frame);
    if (frame.nodes[4].x != opxy::draw::hidden_x * opxy::draw::unit) return fail("grain beads");
    for (int k = 0; k < 64; ++k) {
        for (int j = 0; j < 8; ++j) input.slots[j] = (k >> (j % 6) & 1) ? 2147483647 : 0;
        input.held_notes = k & 1;
        input.elapsed = (k & 2) ? 102 : 1;
        fmshaker::display(state, screen, frame);
        if (!opxy::draw::valid(frame)) return fail("extreme frame");
    }
    input.reduced_motion = 1; input.held_notes = 1; input.elapsed = 20;
    fmshaker::display(state, screen, frame);
    const opxy::u32 phase = state.phase;
    fmshaker::display(state, screen, frame);
    if (state.phase != phase || state.swing || !opxy::draw::valid(frame)) return fail("reduced motion");
    std::printf("shaker screen ok (shake %d px, bead travel %d..%d)\n", (hi - lo) >> 10, bead_lo, bead_hi);
    return 0;
}
