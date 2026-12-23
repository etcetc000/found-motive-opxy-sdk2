#include "../display.cpp"
#include <cstring>

int main() {
    electric::DisplayState state{};
    electric::Frame frame{};
    opxy::draw::Input input{};
    const opxy::SynthScreenInput screen{input, false, {}, {}, {}};
    electric::display_reset(state);
    for (unsigned i = 0; i < 4; ++i) input.shown[i] = i;
    const char* modes[] = {"major", "minor", "maj7", "min7", "maj add", "min add", "notes", "lead"};
    const char* patterns[] = {"folk 8", "pop 4a", "ballad", "pop 4b", "island", "pop 4c", "neosoul", "pop 3a", "regton", "pop 3b", "waltz", "rock 4a", "pop 16", "rock 4b", "slowarp", "rock 4c", "muted", "rock 3a", "single", "rock 3b", "travis", "alt 4a", "arp bal", "alt 4b", "roll", "alt 4c", "p-i-m-a", "alt 3a", "slowpik", "alt 3b", "riff 4a", "riff 4b", "riff 4c", "riff 4d", "riff 3a", "riff 3b", "alt r4a", "alt r4b", "alt r3a", "alt r3b"};
    for (unsigned i = 0; i < 40; ++i) {
        input.slots[1] = ((i % 8) * 2ull + 1) * 0x40000000ull / 8;
        input.slots[2] = (i * 2ull + 1) * 0x40000000ull / 40;
        ++input.note_serial;
        input.elapsed = 34;
        electric::display(state, screen, frame);
        if (!opxy::draw::valid(frame) || std::strcmp(frame.header[1], modes[i % 8]) ||
            std::strcmp(frame.header[2], patterns[i])) return 1;
    }
    for (unsigned i = 0; i < 4; ++i) input.shown[i] = 4 + i;
    electric::display(state, screen, frame);
    return frame.header[0][0] != 0;
}
