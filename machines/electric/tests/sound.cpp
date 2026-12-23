#include "../engine.cpp"
#include <cstdio>

int main() {
    unsigned signature = 2166136261u;
    for (unsigned i = 0; i < 42; ++i) {
        electric::Voice voice{};
        electric::Shared shared{};
        electric::initialize(voice, shared, 1);
        electric::start(voice, shared, 1);
        opxy::i32 output[64]{}, params[8]{};
        opxy::u32 pitch[64]{};
        for (auto& value : pitch) value = 25480119u;
        const unsigned mode = i < 40 ? i % 6 : i - 34;
        params[1] = (mode * 2ull + 1) * 0x40000000ull / 8;
        params[2] = ((i % 40) * 2ull + 1) * 0x40000000ull / 40;
        params[4] = 0x40000000;
        bool audible = false;
        for (unsigned block = 0; block < 420; ++block) {
            const opxy::Transport transport{1200, block * 64 * 192 / 44100, true};
            electric::render(voice, shared, 1, output, params, pitch, transport);
            for (auto sample : output) {
                if (sample) audible = true;
                signature = (signature ^ unsigned(sample)) * 16777619u;
            }
        }
        const unsigned expected = i >= 30 ? i : i % 2 ? 15 + i / 2 : i / 2;
        if (!audible || (i < 40 && voice.pattern != expected)) {
            std::printf("Check Electric mode %u, position %u\n", mode, i);
            return 1;
        }
        electric::destroy(voice, shared, 1);
    }
    // Output before reusing the interpolation tap, including every pattern and both extra modes.
    if (signature != 0x857bdef5u) {
        std::puts("Check Electric output across delay wraps and strums.");
        return 1;
    }
    return 0;
}
