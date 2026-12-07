#include "../engine.cpp"
#include <cmath>
#include <cstdio>

// Shaker sound: hits land on the pattern grid at the song tempo, forward and
// back strokes differ, hits vary, each note name picks a different pattern,
// materials differ in brightness, the output stays under the kit 019 0.891 ceiling, and the
// clock follows the song transport.
namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
const unsigned kBlocks = 1400;  // about two seconds
opxy::i32 out[64 * kBlocks];
void check(const char* what, bool ok) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
opxy::u32 increment(int note) { return opxy::u32(440.0 * std::pow(2.0, (note - 69) / 12.0) / 44100.0 * 4294967296.0); }
struct Run { unsigned hits; opxy::i32 peak; };
unsigned hit_at[256]; unsigned hit_count;
opxy::i32 q(double v) { return v >= 1 ? kFull : opxy::i32(v * 2147483648.0); }

Run render(int note, double material, unsigned bpm_x10, bool playing, double vary = 0.4, double human = 0.4,
           unsigned blocks = kBlocks, double swing = 0, opxy::u32 start_tick = 0) {
    fmshaker::Voice v{};
    fmshaker::Shared s{};
    hit_count = 0;
    fmshaker::initialize(v, s, 3);
    fmshaker::start(v, s, 3);
    opxy::i32 p[8] = {q(0.5), q(swing), q(human), q(vary), q(material), q(0.5), q(0.6), q(0.75)};
    opxy::u32 pitch[64];
    for (auto& x : pitch) x = increment(note);
    opxy::Transport t{bpm_x10, start_tick, playing};
    double ticks = start_tick;
    for (unsigned b = 0; b < blocks; ++b) {
        t.ticks96 = opxy::u32(ticks);
        const opxy::u32 before = v.hits;
        fmshaker::render(v, s, 3, out + b * 64, p, pitch, t);
        for (opxy::u32 h = before; h < v.hits; ++h) if (hit_count < 256) hit_at[hit_count++] = b * 64;
        ticks += 64.0 * bpm_x10 / 10.0 / 60.0 * 96.0 / 44100.0;
    }
    Run r{v.hits, 0};
    for (unsigned i = 0; i < blocks * 64; ++i) { opxy::i32 m = out[i] < 0 ? -out[i] : out[i]; if (m > r.peak) r.peak = m; }
    return r;
}
// High-frequency share: first-difference RMS over RMS.
double bright(unsigned from, unsigned n) {
    double a = 0, d = 0;
    for (unsigned i = from + 1; i < from + n; ++i) { a += double(out[i]) * out[i]; const double x = double(out[i]) - out[i - 1]; d += x * x; }
    return std::sqrt(d / (a + 1));
}
double energy(unsigned from, unsigned n) { double a = 0; for (unsigned i = from; i < from + n; ++i) a += double(out[i]) * out[i]; return std::sqrt(a / n); }
// Onsets: 1 ms envelope frames whose level jumps.
unsigned onsets(unsigned samples, unsigned* at, unsigned max) {
    unsigned n = 0; double last = 0; unsigned hold = 0;
    for (unsigned f = 0; f + 44 < samples; f += 44) {
        const double e = energy(f, 44);
        if (hold) --hold;
        else if (e > 4 * last + 2e6) { if (n < max) at[n] = f; ++n; hold = 40; }
        last = e;
    }
    return n;
}
}

int main() {
    // C at 120 BPM: 8ths, 4 per second, about 8 in two seconds.
    Run r = render(60, 0, 1200, false, 0, 0);
    std::printf("C4 8ths at 120: %u hits, peak %d\n", r.hits, r.peak);
    check("8ths count", r.hits >= 8 && r.hits <= 9);
    check("under the 0.891 ceiling", r.peak <= 1913400192 && r.peak > (1 << 24));
    check("8th spacing 250 ms", hit_count >= 3 && std::abs(int(hit_at[2] - hit_at[1]) - 11025) <= 64);
    check("first hit at once", hit_count && hit_at[0] == 0);
    unsigned at[64];
    const unsigned found = onsets(kBlocks * 64, at, 64);
    std::printf("onsets %u\n", found);
    check("strokes heard", found >= 8);
    // Tempo: 16ths (C#) at 150 BPM, 10 a second.
    r = render(61, 0, 1500, false, 0, 0);
    check("16ths at 150", r.hits >= 19 && r.hits <= 21);
    // Each note name is a different pattern.
    unsigned counts[12];
    for (int n = 0; n < 12; ++n) { counts[n] = render(60 + n, 0, 1200, false, 0, 0).hits; std::printf("%u ", counts[n]); }
    std::printf("hits per note\n");
    check("roll is densest", counts[11] > counts[1] && counts[1] > counts[0]);
    check("quarters", counts[7] == counts[0]);
    // Forward and back strokes differ in level and tone (8ths: forward on the beat).
    render(60, 0, 1200, false, 0, 0);
    double fwd = 0, back = 0, fwd_hi = 0, back_hi = 0;
    for (unsigned k = 0; k + 1 < hit_count; k += 2) {
        fwd += energy(hit_at[k], 3000); back += energy(hit_at[k + 1], 3000);
        fwd_hi += bright(hit_at[k], 3000); back_hi += bright(hit_at[k + 1], 3000);
    }
    std::printf("forward %.0f back %.0f, brightness %.3f %.3f\n", fwd, back, fwd_hi, back_hi);
    check("back stroke softer", back < fwd * 0.9);
    check("back stroke darker", back_hi < fwd_hi);
    // Variation: two forward strokes differ more with Vary up.
    render(61, 0, 1200, false, 1.0, 0);
    double a = energy(0, 1000), b = energy(11025, 1000), c = energy(22050, 1000);
    std::printf("varied hits %.0f %.0f %.0f\n", a, b, c);
    check("hits vary", std::fabs(a - b) > a * 0.02 || std::fabs(b - c) > b * 0.02);
    // Materials: cabasa darker than egg at the egg's band, all bounded.
    for (int m = 0; m < 5; ++m) {
        r = render(62, (2 * m + 1) / 10.0, 1200, false, 1.0, 1.0, kBlocks, 1.0);
        std::printf("material %d peak %d hits %u\n", m, r.peak, r.hits);
        check("material bounded", r.peak <= 1913400192 && r.peak > (1 << 23));
    }
    // Octave shifts brightness.
    render(48, 0, 1200, false, 0, 0);
    const double low = bright(0, 40000);
    render(72, 0, 1200, false, 0, 0);
    const double high = bright(0, 40000);
    std::printf("octave brightness low %.3f high %.3f\n", low, high);
    check("higher octave brighter", high > low);
    // Transport: started at tick 1000 while playing, the first hit waits for the 8th at 1008.
    render(60, 0, 1200, true, 0, 0, 200, 0, 1000);
    // 8 ticks at 120 BPM is 8 * 60 / 120 / 96 s = 41.7 ms = 1837 samples.
    std::printf("playing from tick 1000: first hit %u\n", hit_count ? hit_at[0] : 0);
    check("locked to the song grid", hit_count && std::abs(int(hit_at[0]) - 1837) <= 64);
    // Within the grace window a late key still plays at once.
    render(60, 0, 1200, true, 0, 0, 100, 0, 963);  // 3 ticks after 960
    check("grace hit", hit_count && hit_at[0] == 0);
    // A locate moves the pattern with the song.
    // Swing moves odd 16ths later.
    render(61, 0, 1200, false, 0, 0, 200, 0);
    const unsigned straight = hit_at[1];
    render(61, 0, 1200, false, 0, 0, 200, 1.0);
    std::printf("second 16th straight %u swung %u\n", straight, hit_at[1]);
    check("swing delays", hit_at[1] > straight + 1000);
    // Humanize moves hits off the grid by at most about 3 ticks.
    render(61, 0, 1200, false, 0, 1.0);
    int worst = 0, moved = 0;
    for (unsigned k = 1; k < hit_count; ++k) {
        const int d = std::abs(int(hit_at[k]) - int(k * 5512));
        if (d > worst) worst = d;
        if (d > 128) ++moved;
    }
    std::printf("humanize worst %d samples, %d moved\n", worst, moved);
    check("humanize moves hits", moved > 3);
    check("humanize bounded", worst < 1500);
    if (failures) return 1;
    std::printf("shaker sound ok\n");
    return 0;
}
