#include <cstring>
#include "../display.cpp"
#include <cstdio>

// Kit 018 screen: the strings rest still, a strum sets all six swinging and
// they ring out, Notes mode plucks one string at a time, a held chord keeps
// them moving, page 1 headers name Key, Mode and Pattern, Touch names Finger or
// Pick, every extreme stays in bounds and reduced motion holds still.
static int fail(const char* m) { std::printf("FAIL %s\n", m); return 1; }
static opxy::i32 slot(double v) { return opxy::i32(v * 2147483648.0); }
// Total swing of the strings away from their rests, px.
static opxy::i32 motion(const guitar::Frame& f) {
    opxy::i32 sum = 0;
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < 32; ++i) {
            const int str = p * 2 + (i >= 16);
            const opxy::i32 d = f.paths[p].points[i].y - guitar::kRow[str] * opxy::draw::unit;
            sum += (d < 0 ? -d : d) >> 10;
        }
    return sum;
}
static int moving_strings(const guitar::DisplayState& s) { int n = 0; for (int i = 0; i < 6; ++i) n += s.amp[i] > 300; return n; }
int main() {
    guitar::DisplayState state{};
    guitar::Frame frame{};
    opxy::draw::Input input{};
    const opxy::SynthScreenInput screen{input, false, {}, {}, {}};
    input.elapsed = 34;
    guitar::display_reset(state);
    guitar::display(state, screen, frame);
    if (!opxy::draw::valid(frame)) return fail("rest frame");
    if (motion(frame) != 0) return fail("rest still");
    input.note_serial = 1;
    opxy::i32 hi = 0;
    int most = 0;
    for (int i = 0; i < 20; ++i) {
        guitar::display(state, screen, frame);
        if (!opxy::draw::valid(frame)) return fail("strum frame");
        if (motion(frame) > hi) hi = motion(frame);
        if (moving_strings(state) > most) most = moving_strings(state);
    }
    if (hi < 20 || most != 6) return fail("strum swings all six");
    for (int i = 0; i < 300; ++i) guitar::display(state, screen, frame);
    if (motion(frame) != 0) return fail("rings out");
    input.held_notes = 1;
    for (int i = 0; i < 200; ++i) guitar::display(state, screen, frame);
    if (moving_strings(state) != 0 || state.amp[0] == 0) return fail("held keeps moving");
    input.held_notes = 0;
    for (int i = 0; i < 300; ++i) guitar::display(state, screen, frame);
    // Notes mode: one string per key, never the same string twice running.
    input.slots[1] = slot(6.5 / 7);
    int last = -1;
    for (int k = 0; k < 6; ++k) {
        input.note_serial += 1;
        for (int i = 0; i < 4; ++i) guitar::display(state, screen, frame);
        int lit = -1, count = 0;
        for (int s = 0; s < 6; ++s) if (state.amp[s] > 700) { lit = s; ++count; }
        if (count != 1 || lit == last) return fail("notes mode plucks one string");
        last = lit;
        for (int i = 0; i < 300; ++i) guitar::display(state, screen, frame);
    }
    input.slots[1] = 0;
    input.shown[0] = 0; input.shown[1] = 1; input.shown[2] = 2; input.shown[3] = 3;
    input.slots[0] = slot(9.5 / 12); input.slots[1] = slot(3.5 / 7); input.slots[2] = slot(3.5 / 15);
    guitar::display(state, screen, frame);
    if (std::strcmp(frame.header[0], "Am") || std::strcmp(frame.header[1], "min7") ||
        std::strcmp(frame.header[2], "neosoul") || frame.header[3][0]) return fail("page 1 header");
    input.slots[0] = slot(1.5 / 12); input.slots[1] = slot(4.5 / 7); input.slots[2] = 2147483647;
    guitar::display(state, screen, frame);
    if (std::strcmp(frame.header[0], "Db") || std::strcmp(frame.header[1], "maj add") ||
        std::strcmp(frame.header[2], "alt 3b")) return fail("major header");
    input.slots[1] = slot(6.5 / 7);
    guitar::display(state, screen, frame);
    if (std::strcmp(frame.header[0], "Db") || std::strcmp(frame.header[1], "notes")) return fail("notes header");
    input.shown[0] = 4; input.shown[1] = 5; input.shown[2] = 6; input.shown[3] = 7;
    input.slots[4] = slot(0.75);
    guitar::display(state, screen, frame);
    if (std::strcmp(frame.header[0], "pick") || frame.header[1][0] || frame.header[2][0]) return fail("page 2 header");
    input.slots[4] = slot(0.25);
    guitar::display(state, screen, frame);
    if (std::strcmp(frame.header[0], "finger")) return fail("finger header");
    for (int k = 0; k < 256; ++k) {
        for (int j = 0; j < 8; ++j) input.slots[j] = (k >> (j % 6) & 1) ? 2147483647 : 0;
        for (int j = 0; j < 4; ++j) input.shown[j] = opxy::u32((k + j) & 7);
        input.held_notes = k & 1;
        input.note_serial += k & 4 ? 1 : 0;
        input.elapsed = (k & 2) ? 102 : (k & 8) ? 0 : 1;
        guitar::display(state, screen, frame);
        if (!opxy::draw::valid(frame)) return fail("extreme frame");
    }
    input.reduced_motion = 1; input.note_serial += 1; input.elapsed = 20;
    guitar::display(state, screen, frame);
    guitar::display(state, screen, frame);
    if (motion(frame) != 0 || !opxy::draw::valid(frame)) return fail("reduced motion");
    std::printf("guitar screen ok (strum %d px)\n", hi);
    return 0;
}
