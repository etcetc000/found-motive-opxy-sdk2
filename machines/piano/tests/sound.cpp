#include "../engine.cpp"
#include <cmath>
#include <cstdio>

namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
const opxy::i32 kHalf = 1073741824;
const unsigned kBlocks = 690;  // about one second
opxy::i32 out[64 * kBlocks];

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

double rms(const opxy::i32* s, unsigned n) {
    double a = 0;
    for (unsigned i = 0; i < n; ++i) a += double(s[i]) * s[i];
    return std::sqrt(a / n);
}

opxy::i32 peak_of(const opxy::i32* s, unsigned n) {
    opxy::i32 p = 0;
    for (unsigned i = 0; i < n; ++i) { const opxy::i32 m = s[i] < 0 ? -s[i] : s[i]; if (m > p) p = m; }
    return p;
}

void render(opxy::i32 tone, opxy::i32 decay, opxy::i32 chorus, opxy::i32 level, double hz, unsigned blocks,
            unsigned restrike_every = 0) {
    piano::Voice voice{};
    piano::Shared shared{};
    piano::initialize(voice, shared, 0);
    piano::start(voice, shared, 0);
    opxy::i32 params[4] = {tone, decay, chorus, level};
    opxy::u32 pitch[opxy::block_frames];
    const double step = hz * 4294967296.0 / 44100.0;
    for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = static_cast<opxy::u32>(step);
    for (unsigned b = 0; b < blocks; ++b) {
        if (restrike_every && b && b % restrike_every == 0) piano::start(voice, shared, 0);
        piano::render(voice, shared, 0, out + b * opxy::block_frames, params, pitch);
    }
}
}

int main() {
    const unsigned n = 64 * kBlocks;
    render(kHalf, kHalf, 0, kFull, 220.0, kBlocks);
    const double f1 = goertzel(out + 4410, 8820, 220.0);
    const double off = goertzel(out + 4410, 8820, 233.08);
    check("fundamental at the played pitch", f1 > off * 20.0);
    const double early = rms(out + 2205, 4410);
    const double late = rms(out + n - 4410, 4410);
    std::printf("decay early %.0f late %.0f\n", early, late);
    check("note decays", late < early * 0.8 && late > 0);
    check("first strike under half scale", peak_of(out, n) <= kHalf);

    render(kHalf, 0, 0, kFull, 220.0, kBlocks);
    const double short_late = rms(out + n - 4410, 4410);
    render(kHalf, kFull, 0, kFull, 220.0, kBlocks);
    const double long_late = rms(out + n - 4410, 4410);
    std::printf("decay knob short %.0f long %.0f\n", short_late, long_late);
    check("decay knob lengthens the note", long_late > short_late * 4.0);

    render(0, kFull, 0, kFull, 220.0, 64);
    const double dark = goertzel(out + 1024, 2048, 880.0 * 1.0003) / goertzel(out + 1024, 2048, 220.0);
    render(kFull, kFull, 0, kFull, 220.0, 64);
    const double bright = goertzel(out + 1024, 2048, 880.0 * 1.0003) / goertzel(out + 1024, 2048, 220.0);
    std::printf("tone 4th partial ratio dark %.5f bright %.5f\n", dark, bright);
    check("tone brightens", bright > dark * 4.0);

    // Chorus: two strings a few cents apart beat, so short-window loudness wobbles.
    double wobble[2];
    for (int c = 0; c < 2; ++c) {
        render(kHalf, kFull, c ? kFull : 0, kFull, 220.0, kBlocks);
        double lo = 1e300, hi = 0;
        for (unsigned w = 4; w < kBlocks / 16; ++w) {
            const double r = rms(out + w * 1024, 1024);
            const double ref = rms(out + (w - 1) * 1024, 1024);
            const double ratio = r / (ref + 1);
            if (ratio < lo) lo = ratio;
            if (ratio > hi) hi = ratio;
        }
        wobble[c] = hi - lo;
    }
    std::printf("chorus wobble off %.4f on %.4f\n", wobble[0], wobble[1]);
    check("chorus beats", wobble[1] > wobble[0] * 2.0);

    render(kFull, kFull, kFull, kFull, 110.0, kBlocks, 20);
    check("repeated strikes stay under half scale", peak_of(out, n) <= kHalf);
    render(kFull, kFull, kFull, kFull, 4186.0, 200);
    check("top C stays under half scale", peak_of(out, 64 * 200) <= kHalf);
    check("top C sounds", rms(out, 64 * 200) > 1e6);

    render(kHalf, kHalf, 0, 0, 440.0, 8);
    check("level zero stays quiet", peak_of(out, 64 * 8) < 4096);
    check("voice is 120 bytes", sizeof(piano::Voice) == 120);

    if (failures) {
        std::printf("%d piano checks failed\n", failures);
        return 1;
    }
    std::puts("piano sound ok");
    return 0;
}
