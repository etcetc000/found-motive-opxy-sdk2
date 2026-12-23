// SDK 2 supplies normalized words. Check the same words in the UI and note path.
#include "../player.cpp"
#include <cstring>
#include <cstdio>

int main() {
    const char* names[] = {"major", "minor", "dorian", "mixo", "hrm min", "pnt maj", "pnt min"};
    int failures = 0;
    for (unsigned i = 0; i < 32768; ++i) {
        opxy::player::Controls controls{};
        controls.lowest_key = 53;
        controls.value[2] = static_cast<opxy::i32>((i << 16) | 65535u);
        const unsigned position = i * 21 / 32768;
        scalechord::State state{};
        opxy::player::Display display{};
        scalechord::display(state, controls, display);
        if (std::strcmp(display.values[2], names[position % 7])) ++failures;
        opxy::player::Controls reference = controls;
        reference.value[2] = static_cast<opxy::i32>((2ull * (position % 7) + 1) * 0x40000000ull / 21);
        for (unsigned note = 60; note < 72; ++note) {
            scalechord::State fresh{};
            opxy::player::Plan actual{}, expected{};
            if (!scalechord::press(state, controls, note, 90, actual) ||
                !scalechord::press(fresh, reference, note, 90, expected) ||
                actual.count != 1 || expected.count != 1 ||
                actual.tones[0].pitch != expected.tones[0].pitch) ++failures;
            if (scalechord::release(state, note)) ++failures;
        }
    }
    if (failures) std::printf("%d scale range failures\n", failures);
    return failures ? 1 : 0;
}
