#include "../engine.cpp"
#include <cmath>
#include <cstdio>

// Guitar sound: every sampled pitch lands within 3 cents of equal temperament
// (the recordings run 8 to 14 cents flat and the step tables correct them),
// patterns stay locked to the tempo at 75, 88 and 120 BPM, a chord change keeps
// the pattern's phase, the chord follows the key, and nothing clips at any
// extreme.
namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
const unsigned kMaxBlocks = 6000;
opxy::i32 out[64 * kMaxBlocks];
void check(const char* what, bool ok) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
double hz(int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); }
opxy::u32 increment(double f) { return opxy::u32(f / 44100.0 * 4294967296.0); }
opxy::i32 q(double v) { return v >= 1 ? kFull : opxy::i32(v * 2147483648.0); }
struct Rig {
    guitar::Voice v{};
    guitar::Shared s{};
    opxy::i32 p[8];
    opxy::Transport t{880, 0, true};
    double ticks = 0;
    explicit Rig(int pattern, int mode = 0, double all = -1) {
        guitar::initialize(v, s, 3);
        guitar::start(v, s, 3);
        const double x[8] = {0.5 / 12, (mode + 0.5) / 7, (pattern + 0.5) / guitar::kPatternCount, 0, 0.4, 0.3, 0.3, 0.4};
        for (int i = 0; i < 8; ++i) p[i] = q(all >= 0 && i > 2 ? all : x[i]);
    }
    void run(int note, unsigned from, unsigned blocks) {
        opxy::u32 pitch[64];
        for (auto& x : pitch) x = increment(hz(note));
        for (unsigned b = from; b < from + blocks; ++b) {
            t.ticks96 = opxy::u32(ticks);
            guitar::render(v, s, 3, out + (b % kMaxBlocks) * 64, p, pitch, t);
            ticks += 64.0 * t.bpm_x10 / 10.0 / 60.0 * 96.0 / 44100.0;
        }
    }
};
// Cents off equal temperament from harmonics 2 to 4 (a real string's
// stiffness stretches the upper partials, so the median of the low ones):
// a fine Hann-windowed DFT scan around each, 0.1 cent steps.
double cents_at(unsigned at, double f0) {
    const unsigned n = 16384;
    double c[3];
    for (int k = 2; k <= 4; ++k) {
        double best = 0, bc = 0;
        for (int s = -150; s <= 150; ++s) {
            const double f = k * f0 * std::pow(2.0, s / 12000.0), w = 2 * 3.14159265358979323846 * f / 44100.0;
            double re = 0, im = 0;
            for (unsigned i = 0; i < n; ++i) {
                const double h = 0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * i / n), x = out[at + i] * h;
                re += x * std::cos(w * i); im -= x * std::sin(w * i);
            }
            const double m = re * re + im * im;
            if (m > best) { best = m; bc = s / 10.0; }
        }
        c[k - 2] = bc;
    }
    const double lo = std::fmin(c[0], std::fmin(c[1], c[2])), hi = std::fmax(c[0], std::fmax(c[1], c[2]));
    return c[0] + c[1] + c[2] - lo - hi;
}
}

int main() {
    // Tuning: one string at a time through the sample tables.
    double worst = 0;
    for (int note = 40; note <= 84; note += 4) {
        guitar::Voice v{};
        guitar::Shared s{};
        guitar::initialize(v, s, 3);
        guitar::pluck(v, 0, opxy::u32(note), 20000, 0, 32767, 32767, 0u);
        opxy::i32 p[8] = {0, 0, 0, 0, kFull, 0, 0, 0};
        for (unsigned b = 0; b < 600; ++b) { guitar::block_update(v, p); guitar::play(v, out + b * 64, 0, 64, p); }
        const double c = cents_at(8000, hz(note));
        if (std::fabs(c) > std::fabs(worst)) worst = c;
        if (std::fabs(c) > 3) std::printf("note %d %.2f cents\n", note, c);
        check("in tune", std::fabs(c) <= 3);
    }
    // Tempo lock: folk 8ths over two bars strums twice its events, and the
    // first strum of bar 2 lands within the strum lead of the bar line.
    const unsigned tempi[3] = {750, 880, 1200};
    for (unsigned ti = 0; ti < 3; ++ti) {
        Rig r(0);
        r.t.bpm_x10 = tempi[ti];
        const double bar = 384.0 / 96.0 * 60.0 / (tempi[ti] / 10.0) * 44100.0;
        const unsigned blocks = unsigned((2 * bar - 1200) / 64);  // stop short of bar 3's leading strum
        unsigned first_after = 0;
        for (unsigned b = 0; b < blocks; ++b) {
            const opxy::u32 n = r.v.strums;
            r.run(60, b, 1);
            if (r.v.strums != n && !first_after && b * 64 + 64 > bar - 2000) first_after = b * 64 + 64;
        }
        const unsigned want = 2 * guitar::kPatterns[0].count;
        if (r.v.strums != want) std::printf("bpm %u strums %u want %u\n", tempi[ti], r.v.strums, want);
        check("pattern count", r.v.strums == want);
        const double off = (double(first_after) - bar) / 44.1;
        if (std::fabs(off) > 30) std::printf("bpm %u bar 2 off %.1f ms\n", tempi[ti], off);
        check("on the bar", std::fabs(off) <= 30);
    }
    // A chord change between events keeps the phase: same strum count as
    // holding one chord, plus at most one entry strike.
    {
        Rig a(0), b(0);
        const unsigned half = unsigned(384.0 / 96.0 * 60.0 / 88.0 * 44100.0 / 64);
        a.run(60, 0, 2 * half);
        b.run(60, 0, half * 7 / 16);
        b.run(67, half * 7 / 16, 2 * half - half * 7 / 16);
        check("phase kept", b.v.strums >= a.v.strums && b.v.strums <= a.v.strums + 1);
        check("chord follows key", b.v.chord != a.v.chord);
    }
    // Kit 018: the device's own note sequences. A new key (a new voice, or the same
    // voice restarted) carries the pattern on from where it is, with the transport
    // stopped or running; it only changes the chord. Overlap (legato) and a short gap.
    // Kit 019: the device renders a released voice through its amp release and calls
    // destroy only after it, so the gap case keeps rendering the old voice (no destroy).
    for (int playing = 0; playing < 2; ++playing)
        for (int gap = 0; gap < 2; ++gap)
            for (int same = 0; same < 2; ++same) {
                static guitar::Voice va, vb;
                va = guitar::Voice{}; vb = guitar::Voice{};
                guitar::Shared sh{};
                opxy::i32 p[8];
                const double x[8] = {0.5 / 12, 0.5 / 7, 0.5 / 10, 0, 0.4, 0.3, 0.3, 0.4};
                for (int i = 0; i < 8; ++i) p[i] = q(x[i]);
                opxy::Transport t{880, 0, playing != 0};
                double ticks = 0;
                opxy::u32 pa[64], pb[64];
                for (auto& v : pa) v = increment(hz(60));
                for (auto& v : pb) v = increment(hz(67));
                opxy::i32 o[64];
                auto step = [&] { ticks += 64.0 * 88.0 / 60.0 * 96.0 / 44100.0; t.ticks96 = playing ? opxy::u32(ticks) : 0u; };
                guitar::initialize(va, sh, 1);
                guitar::start(va, sh, 1);
                const unsigned first = 700;  // about 1.0 s: two and a half beats into the bar
                for (unsigned b = 0; b < first; ++b) { guitar::render(va, sh, 1, o, p, pa, t); step(); }
                const opxy::u32 at = va.clock_ticks;
                guitar::Voice& nv = same ? va : vb;
                const opxy::u32 id = same ? 1u : 2u;
                if (gap) {  // released, then 40 ms of the amp release before the next key
                    for (unsigned b = 0; b < 28; ++b) { guitar::render(va, sh, 1, o, p, pa, t); step(); }
                }
                if (!same) guitar::initialize(vb, sh, 2);
                guitar::start(nv, sh, id);
                for (unsigned b = 0; b < 100; ++b) {
                    if (!same) guitar::render(va, sh, 1, o, p, pa, t);
                    guitar::render(nv, sh, id, o, p, pb, t);
                    step();
                }
                const opxy::u32 want = at + opxy::u32((gap ? 128 : 100) * 64.0 * 88.0 / 60.0 * 96.0 / 44100.0);
                const int off = int(nv.clock_ticks) - int(want);
                if (off > 3 || off < -3)
                    std::printf("carry on: playing %d gap %d same %d: at %u now %u want %u\n", playing, gap, same, at, nv.clock_ticks, want);
                check("pattern carries on across keys", off <= 3 && off >= -3);
                check("new key changes the chord", nv.chord != 0 || nv.has_chord != va.has_chord || same);
            }
    // Kit 019: once the leading voice is destroyed (its release is over), a new key
    // with the transport stopped starts the pattern from its top, not from a stale clock.
    {
        static guitar::Voice va, vb;
        va = guitar::Voice{}; vb = guitar::Voice{};
        guitar::Shared sh{};
        opxy::i32 p[8];
        const double x[8] = {0.5 / 12, 0.5 / 7, 0.5 / 10, 0, 0.4, 0.3, 0.3, 0.4};
        for (int i = 0; i < 8; ++i) p[i] = q(x[i]);
        opxy::Transport t{880, 0, false};
        opxy::u32 pa[64];
        for (auto& v : pa) v = increment(hz(60));
        opxy::i32 o[64];
        guitar::initialize(va, sh, 1);
        guitar::initialize(vb, sh, 2);
        guitar::start(va, sh, 1);
        for (unsigned b = 0; b < 700; ++b) guitar::render(va, sh, 1, o, p, pa, t);
        guitar::destroy(va, sh, 1);
        guitar::start(vb, sh, 2);
        guitar::render(vb, sh, 2, o, p, pa, t);
        check("fresh key after the release starts the pattern", vb.clock_ticks < 4u);
    }
    // No clipping: every pattern with every control at both ends.
    opxy::i32 peak = 0;
    for (unsigned pat = 0; pat < guitar::kPatternCount; ++pat)
        for (int e = 0; e < 2; ++e) {
            Rig r(pat, pat % 6, e);
            for (unsigned b = 0; b < 1400; ++b) {
                r.run(60 + (b / 300) * 5, b, 1);
                for (unsigned i = 0; i < 64; ++i) {
                    const opxy::i32 x = out[(b % kMaxBlocks) * 64 + i];
                    const opxy::i32 m = x < 0 ? -x : x;
                    if (m > peak) peak = m;
                }
            }
        }
    check("peak within declared", peak <= 1913400192);
    std::printf("guitar sound %s (worst tuning %.2f cents, peak %.3f)\n", failures ? "FAILED" : "ok", worst, peak / 2147483648.0);
    {
        // Notes mode: a key plays its own pitch (within 5 cents with the round robin),
        // and two strikes of the same key never come out identical.
        Rig a(0, 6);
        a.run(64, 0, 300);
        check("notes mode pitch", std::fabs(cents_at(64 * 40, hz(64))) <= 5.0);
        double e1 = 0; for (unsigned i = 0; i < 64 * 40; ++i) e1 += double(out[i]) * out[i];
        static opxy::i32 first[64 * 40];
        for (unsigned i = 0; i < 64 * 40; ++i) first[i] = out[i];
        guitar::start(a.v, a.s, 3);
        a.run(64, 0, 40);
        bool same = true; for (unsigned i = 0; i < 64 * 40; ++i) same &= first[i] == out[i];
        check("notes mode sounds", e1 > 0);
        check("notes mode round robin", !same);
    }
    return failures ? 1 : 0;
}
