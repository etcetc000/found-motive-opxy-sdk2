#include "../fx.cpp"
#include <cmath>
#include <cstdio>
#include <vector>

// Tape character checks: an exact null at the neutral settings, then each
// control on its own, at a low and a high setting.
namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
const opxy::u32 kCount = 16384u / 4u;
opxy::i32 words[16384 / 4];

void check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

opxy::i32 word(double value) { return static_cast<opxy::i32>(value * kFull); }

struct Take {
    std::vector<double> in_l, in_r, out_l, out_r;
};

// Stereo input: a sine on the left, a different sine on the right, so a
// swapped or summed channel shows up. `amplitude` 0 is silence.
Take run(const opxy::i32* params, double amplitude, double hz, int blocks) {
    tapechar::State state{};
    tapechar::initialize(state);
    for (opxy::u32 i = 0; i < kCount; ++i) words[i] = static_cast<opxy::i32>(0x7fff7fffu ^ (i * 2654435761u));
    Take t;
    opxy::i32 left[opxy::block_frames], right[opxy::block_frames];
    long n = 0;
    for (int b = 0; b < blocks; ++b) {
        for (unsigned i = 0; i < opxy::block_frames; ++i, ++n) {
            left[i] = word(amplitude * std::sin(6.283185307 * hz * n / 44100.0));
            right[i] = word(amplitude * 0.8 * std::sin(6.283185307 * hz * 1.5 * n / 44100.0 + 1.0));
            t.in_l.push_back(left[i] / 2147483648.0);
            t.in_r.push_back(right[i] / 2147483648.0);
        }
        tapechar::process(state, opxy::Buffer{words, kCount}, left, right, const_cast<opxy::i32*>(params));
        for (unsigned i = 0; i < opxy::block_frames; ++i) {
            t.out_l.push_back(left[i] / 2147483648.0);
            t.out_r.push_back(right[i] / 2147483648.0);
        }
    }
    return t;
}

double peak(const std::vector<double>& v, size_t from) {
    double p = 0;
    for (size_t i = from; i < v.size(); ++i) p = std::fmax(p, std::fabs(v[i]));
    return p;
}
double rms(const std::vector<double>& v, size_t from) {
    double s = 0;
    for (size_t i = from; i < v.size(); ++i) s += v[i] * v[i];
    return std::sqrt(s / double(v.size() - from));
}
// RMS of output minus input, relative to the input RMS.
double change(const Take& t, size_t from) {
    double d = 0, s = 0;
    for (size_t i = from; i < t.out_l.size(); ++i) {
        d += (t.out_l[i] - t.in_l[i]) * (t.out_l[i] - t.in_l[i]);
        s += t.in_l[i] * t.in_l[i];
    }
    return std::sqrt(d / s);
}
// Harmonic distortion of the left output: energy left after removing the best
// fit at the fundamental (any phase), relative to the signal. Delay and wow
// smear this a little, so it is only used with Wow and Flutter at zero.
double distortion(const Take& t, double hz, size_t from) {
    double c = 0, s = 0, e = 0;
    const size_t n = t.out_l.size() - from;
    for (size_t i = from; i < t.out_l.size(); ++i) {
        const double w = 6.283185307 * hz * double(i) / 44100.0;
        c += t.out_l[i] * std::cos(w);
        s += t.out_l[i] * std::sin(w);
    }
    c *= 2.0 / n;
    s *= 2.0 / n;
    for (size_t i = from; i < t.out_l.size(); ++i) {
        const double w = 6.283185307 * hz * double(i) / 44100.0;
        const double r = t.out_l[i] - c * std::cos(w) - s * std::sin(w);
        e += r * r;
    }
    return std::sqrt(e / n) / std::sqrt((c * c + s * s) / 2.0);
}
// Pitch movement: largest local delay change, from zero crossings of the left
// output against the input, in samples.
double delay_swing(const Take& t, double hz, size_t from) {
    double lo = 1e9, hi = -1e9;
    std::vector<double> in_x, out_x;
    for (size_t i = from + 1; i < t.out_l.size(); ++i) {
        if (t.in_l[i - 1] < 0 && t.in_l[i] >= 0) in_x.push_back(i - t.in_l[i] / (t.in_l[i] - t.in_l[i - 1]));
        if (t.out_l[i - 1] < 0 && t.out_l[i] >= 0) out_x.push_back(i - t.out_l[i] / (t.out_l[i] - t.out_l[i - 1]));
    }
    const double period = 44100.0 / hz;
    size_t j = 0;
    for (size_t k = 0; k < out_x.size(); ++k) {
        while (j + 1 < in_x.size() && in_x[j + 1] <= out_x[k]) ++j;
        if (j >= in_x.size() || in_x[j] > out_x[k]) continue;
        double d = out_x[k] - in_x[j];
        if (d > period / 2) d -= period;  // nearest
        lo = std::fmin(lo, d);
        hi = std::fmax(hi, d);
    }
    return hi - lo;
}
}

int main() {
    // The intermediate change can exceed one Q31 unit. The result must stay in range.
    constexpr opxy::i32 low = -kFull - 1;
    check("rising full-scale step", tapechar::blend(low, kFull, kFull) == kFull - 3);
    check("falling full-scale step", tapechar::blend(kFull, low, kFull) == low + 1);
    check("no change at zero", tapechar::blend(low, kFull, 0) == low);
    {
        tapechar::State drive{};
        tapechar::initialize(drive);
        opxy::i32 params[8] = {0, 0, kFull, 0, kFull};
        opxy::i32 left[64] = {low}, right[64] = {kFull};
        tapechar::process(drive, opxy::Buffer{words, kCount}, left, right, params);
        check("drive keeps both polarities", left[0] > low && left[0] < 0 && right[0] > 0);
    }
    // Knobs: wow, flutter, drive, dust, tone, dry. Neutral is the defaults.
    const opxy::i32 neutral[8] = {0, 0, 0, 0, kFull, 0, 0, 0};
    const size_t settle = 64 * 200;

    // 1. Null: the return is the input, bit for bit, on both channels.
    {
        Take t = run(neutral, 0.5, 220.0, 400);
        double worst = 0;
        for (size_t i = 0; i < t.out_l.size(); ++i)
            worst = std::fmax(worst, std::fmax(std::fabs(t.out_l[i] - t.in_l[i]), std::fabs(t.out_r[i] - t.in_r[i])));
        std::printf("null: largest difference %.3g\n", worst);
        check("neutral settings null against the input", worst == 0.0);
        Take loud = run(neutral, 0.999, 3000.0, 100);
        worst = 0;
        for (size_t i = 0; i < loud.out_l.size(); ++i) worst = std::fmax(worst, std::fabs(loud.out_l[i] - loud.in_l[i]));
        check("null holds at full scale", worst == 0.0);
    }

    // 2. Silence in is silence out at every setting, over old scratch.
    {
        const opxy::i32 all[8] = {kFull, kFull, kFull, kFull, 0, 0, 0, 0};
        check("silence stays silent with every knob up", peak(run(all, 0.0, 0.0, 400).out_l, 0) == 0.0);
    }

    // 3. Wow: a clean delay swing that grows with the knob, no added level or grit.
    {
        double swing[3];
        const double knob[3] = {0.1, 0.5, 1.0};
        for (int k = 0; k < 3; ++k) {
            opxy::i32 p[8] = {word(knob[k]), 0, 0, 0, kFull, 0, 0, 0};
            Take t = run(p, 0.5, 40.0, 2200);  // 3.2 s, more than one wow cycle
            swing[k] = delay_swing(t, 40.0, settle);
            const double level = peak(t.out_l, settle);
            std::printf("wow %.0f%%: delay swing %.1f samples, peak %.4f\n", knob[k] * 100, swing[k], level);
            check("wow does not add level", level < 0.505);
            check("wow keeps the level", level > 0.49);
        }
        check("wow grows with the knob", swing[0] > 1.0 && swing[0] < swing[1] && swing[1] < swing[2]);
        check("full wow stays a gentle swing (about 12 ms)", swing[2] < 560.0);
    }

    // 4. Flutter: a faster, smaller swing.
    {
        double swing[2];
        const double knob[2] = {0.2, 1.0};
        for (int k = 0; k < 2; ++k) {
            opxy::i32 p[8] = {0, word(knob[k]), 0, 0, kFull, 0, 0, 0};
            Take t = run(p, 0.5, 441.0, 400);
            swing[k] = delay_swing(t, 441.0, settle);
            std::printf("flutter %.0f%%: delay swing %.2f samples, peak %.4f\n", knob[k] * 100, swing[k], peak(t.out_l, settle));
            check("flutter does not add level", peak(t.out_l, settle) < 0.505);
        }
        check("flutter grows with the knob", swing[0] > 0.5 && swing[0] < swing[1] && swing[1] < 30.0);
    }

    // 5. Drive: the only control that adds harmonics, more as it rises, bounded.
    {
        double thd[4];
        const double knob[4] = {0.0, 0.1, 0.5, 1.0};
        for (int k = 0; k < 4; ++k) {
            opxy::i32 p[8] = {0, 0, word(knob[k]), 0, kFull, 0, 0, 0};
            Take t = run(p, 0.7, 441.0, 300);
            thd[k] = distortion(t, 441.0, settle);
            std::printf("drive %.0f%%: distortion %.4f, peak %.3f\n", knob[k] * 100, thd[k], peak(t.out_l, settle));
            check("drive never clips", peak(t.out_l, settle) < 0.99);
        }
        check("no drive, no distortion", thd[0] < 1e-4);
        check("drive comes in gradually", thd[1] > thd[0] && thd[1] < 0.03 && thd[1] < thd[2] && thd[2] < thd[3]);
        // Wow, flutter and dust add no harmonics of their own at a steady tone.
        opxy::i32 dusty[8] = {0, 0, 0, 0, kFull, 0, 0, 0};
        check("tone open adds no distortion", distortion(run(dusty, 0.7, 441.0, 300), 441.0, settle) < 1e-4);
    }

    // 6. Dust: sparse, soft crackle on top of the signal; none at zero.
    {
        const double knob[3] = {0.1, 0.5, 1.0};
        double prev = 0;
        for (int k = 0; k < 3; ++k) {
            opxy::i32 p[8] = {0, 0, 0, word(knob[k]), kFull, 0, 0, 0};
            Take t = run(p, 0.3, 220.0, 1400);
            const double c = change(t, settle);
            size_t busy = 0;
            for (size_t i = settle; i < t.out_l.size(); ++i) busy += std::fabs(t.out_l[i] - t.in_l[i]) > 0.001;
            const double share = double(busy) / double(t.out_l.size() - settle);
            double step = 0;
            for (size_t i = settle + 1; i < t.out_l.size(); ++i)
                step = std::fmax(step, std::fabs((t.out_l[i] - t.in_l[i]) - (t.out_l[i - 1] - t.in_l[i - 1])));
            std::printf("dust %.0f%%: change %.4f, busy %.3f of samples, sharpest crackle step %.4f\n", knob[k] * 100, c, share, step);
            check("dust is sparse", share < 0.25);
            check("dust is soft", step < 0.05);
            check("dust grows with the knob", c > prev);
            prev = c;
        }
    }

    // 7. Tone: open at its default (null above); closed darkens the top.
    {
        opxy::i32 dark[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        Take t = run(dark, 0.25, 8000.0, 400);
        std::printf("tone 0%%: 8 kHz rms %.4f\n", rms(t.out_l, settle));
        check("tone at zero darkens 8 kHz", rms(t.out_l, settle) < 0.25 * 0.707 * 0.2);
        opxy::i32 mid[8] = {0, 0, 0, 0, word(0.6), 0, 0, 0};
        Take m = run(mid, 0.25, 8000.0, 400);
        check("tone in the middle is in between", rms(m.out_l, settle) > rms(t.out_l, settle) && rms(m.out_l, settle) < 0.25 * 0.707);
    }

    // 8. Every knob up stays bounded and drains to silence after the input stops.
    {
        opxy::i32 all[8] = {kFull, kFull, kFull, kFull, kFull, 0, 0, 0};
        tapechar::State state{};
        tapechar::initialize(state);
        opxy::i32 left[opxy::block_frames], right[opxy::block_frames];
        double hot = 0, tail = 0;
        for (int b = 0; b < 800; ++b) {
            for (unsigned i = 0; i < opxy::block_frames; ++i)
                left[i] = right[i] = b < 400 ? word(0.95 * std::sin(0.05 * (b * 64 + i))) : 0;
            tapechar::process(state, opxy::Buffer{words, kCount}, left, right, all);
            for (unsigned i = 0; i < opxy::block_frames; ++i) {
                const double v = std::fabs(left[i] / 2147483648.0);
                if (b < 400) hot = std::fmax(hot, v);
                else if (b > 650) tail = std::fmax(tail, v);
            }
        }
        check("every knob up stays under full scale", hot < 0.99);
        check("tail drains to silence", tail < 1e-6);
    }

    // Kit 008: Wow and Flutter at device-like quiet send levels. Kit 007 kept
    // only the top 16 bits of each delayed sample, so on the device (sends far
    // below the host test level) the moving path, and only it, was grit. The
    // return must scale with the input: the quiet take, scaled up, matches the
    // loud one.
    {
        const opxy::i32 p[8] = {kFull / 2, kFull / 2, 0, 0, kFull, 0, 0, 0};
        Take loud = run(p, 0.5, 440.0, 400);
        for (double scale : {1.0 / 256.0, 1.0 / 4096.0, 1.0 / 32768.0}) {
            Take quiet = run(p, 0.5 * scale, 440.0, 400);
            double worst = 0, ref = peak(loud.out_l, 4000);
            for (size_t i = 4000; i < loud.out_l.size(); ++i) {
                worst = std::fmax(worst, std::fabs(quiet.out_l[i] / scale - loud.out_l[i]));
                worst = std::fmax(worst, std::fabs(quiet.out_r[i] / scale - loud.out_r[i]));
            }
            std::printf("tape wow and flutter at %.0f dBFS: worst error %.6f of the loud take\n", 20.0 * std::log10(0.5 * scale), worst / ref);
            check("wow and flutter are clean at quiet send levels", worst / ref < 0.002);
        }
    }

    if (failures) {
        std::printf("%d tape checks failed\n", failures);
        return 1;
    }
    std::puts("tape sound ok");
    return 0;
}
