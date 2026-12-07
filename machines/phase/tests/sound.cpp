#include "../engine.cpp"
#include <cmath>
#include <cstdio>

namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
const opxy::i32 kHalf = 1073741824;

void check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

double goertzel(const opxy::i32* samples, unsigned count, double hz) {
    const double w = 2.0 * std::acos(-1.0) * hz / 44100.0;
    const double coeff = 2.0 * std::cos(w);
    double s0 = 0, s1 = 0, s2 = 0;
    for (unsigned i = 0; i < count; ++i) {
        s0 = static_cast<double>(samples[i]) + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    return s1 * s1 + s2 * s2 - coeff * s1 * s2;
}

void render(opxy::i32 drive, opxy::i32 bend, opxy::i32 level, opxy::i32 color, double hz,
            opxy::i32* out, unsigned blocks) {
    phase::Voice voice{};
    phase::Shared shared{};
    phase::initialize(voice, shared, 0);
    phase::start(voice, shared, 0);
    opxy::i32 params[4] = {drive, bend, level, color};
    opxy::u32 pitch[opxy::block_frames];
    const double step = hz * 4294967296.0 / 44100.0;
    for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = static_cast<opxy::u32>(step);
    for (unsigned b = 0; b < blocks; ++b)
        phase::render(voice, shared, 0, out + b * opxy::block_frames, params, pitch);
}
}

int main() {
    opxy::i32 out[64 * 32];
    render(0, kHalf, kFull, 0, 440.0, out, 32);
    const double fund = goertzel(out, 64 * 32, 440.0);
    const double third = goertzel(out, 64 * 32, 1320.0);
    check("centered drive 0 is a sine", fund > third * 8.0);

    render(kFull, 0, kFull, 0, 220.0, out, 32);
    const double low = goertzel(out, 64 * 32, 220.0);
    const double odd = goertzel(out, 64 * 32, 660.0);
    check("full drive adds a harmonic", odd > low * 0.02);

    render(kFull, 0, kFull, 0, 441.0, out, 32);
    double mean = 0;
    opxy::i32 top = 0;
    for (unsigned i = 0; i < 64 * 32; ++i) {
        mean += out[i];
        const opxy::i32 mag = out[i] < 0 ? -out[i] : out[i];
        if (mag > top) top = mag;
    }
    mean /= 64.0 * 32.0;
    check("full drive is centered (no DC)", std::fabs(mean) < kFull * 0.01);
    check("full drive stays inside the declared peak", top <= kHalf);

    render(kFull, 0, kFull, 0, 3520.0, out, 32);
    const double high = goertzel(out, 64 * 32, 3520.0);
    const double fold = goertzel(out, 64 * 32, 44100.0 - 4 * 3520.0 * 2);
    check("high notes do not fold back a whine", fold < high * 1e-4);

    render(0, kHalf, 0, 0, 440.0, out, 4);
    opxy::i32 peak = 0;
    for (unsigned i = 0; i < 64 * 4; ++i) {
        const opxy::i32 mag = out[i] < 0 ? -out[i] : out[i];
        if (mag > peak) peak = mag;
    }
    check("level zero stays quiet", peak < 64);
    check("voice is 20 bytes", sizeof(phase::Voice) == 20);

    if (failures) {
        std::printf("%d phase checks failed\n", failures);
        return 1;
    }
    std::puts("phase sound ok");
    return 0;
}
