#include "../display.cpp"
#include <cstdio>
#include <cstring>

// Kit 018 screen: rest is still, a note moves the picture, it settles after the
// release, a held note keeps it alive, extremes stay valid, reduced motion holds.
static int fail(const char* m) { std::printf("FAIL %s\n", m); return 1; }
static unsigned long long sig(groovekit::Frame& f) {
    unsigned long long s = 0;
    for (opxy::u32 p = 0; p < sizeof(f.paths) / sizeof(f.paths[0]); ++p)
        for (opxy::u32 i = 0; i < sizeof(f.paths[0].points) / sizeof(f.paths[0].points[0]); ++i)
            s = s * 31 + f.paths[p].points[i].x * 7 + f.paths[p].points[i].y;
    for (opxy::u32 n = 0; n < sizeof(f.nodes) / sizeof(f.nodes[0]); ++n)
        s = s * 31 + f.nodes[n].x * 3 + f.nodes[n].y * 5 + f.nodes[n].scale + static_cast<unsigned>(f.nodes[n].paint) * 17 + f.nodes[n].shade * 101;
    return s;
}
int main() {
    groovekit::DisplayState state{};
    groovekit::Frame frame{};
    opxy::draw::Input input{};
    const opxy::SynthScreenInput screen{input, false, {}, {}, {}};
    input.elapsed = 20;
    for (int i = 0; i < 4; ++i) input.shown[i] = opxy::u8(i);
    for (int j = 0; j < 8; ++j) input.slots[j] = 1 << 30;
    input.slots[0] = 0;  // a pattern style
    groovekit::display_reset(state);
    groovekit::display(state, screen, frame);
    if (!opxy::draw::valid(frame)) return fail("rest frame");
    unsigned long long a = sig(frame);
    groovekit::display(state, screen, frame);
    if (sig(frame) != a) return fail("rest is still");
    input.note_serial = 1; input.held_notes = 1;
    int moved = 0;
    for (int i = 0; i < 20; ++i) { unsigned long long b = sig(frame); groovekit::display(state, screen, frame); if (sig(frame) != b) ++moved; if (!opxy::draw::valid(frame)) return fail("note frame"); }
    if (moved < 15) return fail("a note moves the screen");
    for (int i = 0; i < 300; ++i) groovekit::display(state, screen, frame);
    a = sig(frame); groovekit::display(state, screen, frame);
    if (sig(frame) == a) return fail("held keeps moving");
    input.held_notes = 0; input.note_off_serial = 1;
    for (int i = 0; i < 600; ++i) groovekit::display(state, screen, frame);
    a = sig(frame); groovekit::display(state, screen, frame);
    if (sig(frame) != a) return fail("settles after release");
    input.slots[0] = 0; input.slots[1] = 0;
    groovekit::display(state, screen, frame);
    if (std::strcmp(frame.texts[0].chars, "PATTERN HIP HOP")) return fail("pattern line");
    if (std::strcmp(frame.header[0], "HipHop") || std::strcmp(frame.header[1], "All")) return fail("headers");
    input.slots[0] = opxy::i32(2147483647.0 * 10.5 / 14);
    input.slots[1] = opxy::i32(2147483647.0 * 2.5 / 8);
    groovekit::display(state, screen, frame);
    if (std::strcmp(frame.texts[0].chars, "ONE SHOT ROCK")) return fail("one-shot line");
    if (std::strcmp(frame.header[0], "Rock") || std::strcmp(frame.header[1], "NoKik")) return fail("names");
    // Kick is off: its ring goes dark.
    { const opxy::u32 off = frame.nodes[2].shade;
      input.slots[1] = 0; groovekit::display(state, screen, frame);
      std::printf("kick step paint off %u on %u\n", unsigned(off), unsigned(frame.nodes[2].shade));
      if (frame.nodes[2].shade == off) return fail("dark part"); }
    input.slots[0] = 0; input.slots[1] = 0;

    for (int k = 0; k < 256; ++k) {
        for (int j = 0; j < 8; ++j) input.slots[j] = (k >> (j % 6) & 1) ? 2147483647 : (k & 64 ? -2147483647 - 1 : 0);
        input.held_notes = k & 1 ? opxy::u32(1 + (k & 7)) : 0;
        input.note_serial += k & 4 ? opxy::u32(1 + (k & 24) / 8) : 0;
        input.elapsed = (k & 2) ? 102 : (k & 32 ? 0 : 1);
        input.track = opxy::u8(k >> 7);
        groovekit::display(state, screen, frame);
        if (!opxy::draw::valid(frame)) return fail("extreme frame");
        for (int i = 0; i < 4; ++i) if (std::strlen(frame.header[i]) > 7) return fail("header length");
    }
    input.reduced_motion = 1; input.held_notes = 1; input.elapsed = 20;
    for (int j = 0; j < 8; ++j) input.slots[j] = 1 << 30;
    input.slots[0] = 0;  // a pattern style
    groovekit::display(state, screen, frame);
    input.note_serial += 1;
    groovekit::display(state, screen, frame);
    a = sig(frame);
    for (int i = 0; i < 10; ++i) groovekit::display(state, screen, frame);
    if (sig(frame) != a) return fail("reduced motion holds still");
    std::printf("groovekit screen ok\n");
    return 0;
}
