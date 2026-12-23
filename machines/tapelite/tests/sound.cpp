#include "../fx.cpp"
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
const opxy::u32 kCount = 352800u / 4u;
opxy::i32 words[352800 / 4];

void check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

// Center of enum entry `index` of `count`.
opxy::i32 pick(unsigned index, unsigned count) { return opxy::i32(((2u * index + 1u) << 14) / count << 16); }

opxy::u32 noise_seed = 1;
opxy::i32 noise() {
    noise_seed = noise_seed * 1664525u + 1013904223u;
    return static_cast<opxy::i32>(noise_seed) >> 2;  // about a quarter of full scale
}

// Runs blocks; input is noise when `loud`, else silence. Appends the output.
void run(tapelite::State& state, opxy::i32* params, opxy::Transport& transport, bool loud, int blocks,
         std::vector<double>& out, std::vector<double>* in = nullptr, opxy::u32 count = kCount) {
    opxy::i32 left[opxy::block_frames], right[opxy::block_frames];
    for (int b = 0; b < blocks; ++b) {
        for (unsigned i = 0; i < opxy::block_frames; ++i) {
            left[i] = right[i] = loud ? noise() : 0;
            if (in) in->push_back(left[i] / 2147483648.0);
        }
        tapelite::process(state, opxy::Buffer{count ? words : nullptr, count}, transport, left, right, params);
        for (unsigned i = 0; i < opxy::block_frames; ++i) {
            check("left and right match", left[i] == right[i]);
            out.push_back(left[i] / 2147483648.0);
        }
    }
}

double rms(const std::vector<double>& v, size_t from, size_t to) {
    double s = 0;
    for (size_t i = from; i < to; ++i) s += v[i] * v[i];
    return std::sqrt(s / double(to - from));
}
double peak(const std::vector<double>& v, size_t from, size_t to) {
    double p = 0;
    for (size_t i = from; i < to; ++i) p = std::fmax(p, std::fabs(v[i]));
    return p;
}
}

int main() {
    // The original mixer clips symmetrically, including at the negative endpoint.
    const opxy::i32 low = -kFull - 1;
    check("positive overload", tapelite::saturate(kFull, kFull) == kFull);
    check("negative overload", tapelite::saturate(low, low) == -kFull);
    check("minimum input", tapelite::saturate(low, 0) == -kFull);
    check("cancellation", tapelite::saturate(low, kFull) == -1);
    for (opxy::u32 i = 0; i < kCount; ++i) words[i] = static_cast<opxy::i32>(0x7fff7fffu ^ (i * 2654435761u));
    opxy::Transport stopped{1200u, 0u, false};
    tapelite::State state{};

    // Garbage scratch and silence in: silence out, in every pattern.
    for (unsigned p = 0; p < 8; ++p) {
        opxy::i32 params[8] = {pick(2, 7), pick(p, 8), kFull, kFull, 0};
        tapelite::initialize(state);
        std::vector<double> out;
        run(state, params, stopped, false, 2000, out);
        check("silence in is silence out over old scratch", peak(out, 0, out.size()) == 0.0);
    }

    // Off passes the live send through.
    {
        opxy::i32 params[8] = {pick(2, 7), pick(0, 8), kFull, kFull, 0};
        tapelite::initialize(state);
        std::vector<double> out, in;
        run(state, params, stopped, true, 400, out, &in);
        double err = 0;
        for (size_t i = 6400; i < out.size(); ++i) err = std::fmax(err, std::fabs(out[i] - in[i] / 2 * 2));
        check("off passes the send", err < 0.01);
    }

    // Hold at 1 beat, 120 BPM: after the latch the output repeats every 22050 samples.
    {
        opxy::i32 params[8] = {pick(2, 7), pick(0, 8), kFull, kFull, 0};
        tapelite::initialize(state);
        std::vector<double> out;
        run(state, params, stopped, true, 400, out);  // fill about 0.58 s
        params[1] = pick(1, 8);
        out.clear();
        run(state, params, stopped, false, 2000, out);
        const size_t L = 22050;
        double diff = 0, level = rms(out, 1000, 21000);
        for (size_t i = 1000; i < 21000; ++i) diff = std::fmax(diff, std::fabs(out[i] - out[i + L]));
        check("hold repeats a loop", level > 0.05);
        check("hold loop period is one beat", diff < 0.002);
        check("hold never clips", peak(out, 0, out.size()) < 0.6);
    }

    // Decay at zero: the loop plays once, then the repeats are gone.
    {
        opxy::i32 params[8] = {pick(2, 7), pick(0, 8), 0, kFull, 0};
        tapelite::initialize(state);
        std::vector<double> out;
        run(state, params, stopped, true, 400, out);
        params[1] = pick(1, 8);
        out.clear();
        run(state, params, stopped, false, 1400, out);
        check("decay zero plays once", rms(out, 1000, 21000) > 0.05 && peak(out, 23000, 80000) < 1e-4);
    }

    // Alt synced to the song: steps 1, 3, 5 and 7 repeat, 0, 2, 4, 6 pass live.
    {
        opxy::i32 params[8] = {pick(0, 7), pick(2, 8), kFull, kFull, 0};  // 1:16 steps
        tapelite::initialize(state);
        opxy::Transport playing{1200u, 0u, true};
        std::vector<double> out, in;
        // 1/16 at 120 BPM is 5512.5 samples; feed ticks per block.
        double tick = 0;
        for (int b = 0; b < 1400; ++b) {
            playing.ticks96 = static_cast<opxy::u32>(tick);
            run(state, params, playing, true, 1, out, &in);
            tick += 64.0 * 96.0 * 120.0 / 60.0 / 44100.0;
        }
        // Middle of an even step (live) and of an odd step (loop).
        const size_t step = 5513;
        double live_err = 0, loop_err = 0;
        for (size_t i = 8 * step + 600; i < 9 * step - 600; ++i) live_err = std::fmax(live_err, std::fabs(out[i] - in[i]));
        for (size_t i = 9 * step + 600; i < 10 * step - 600; ++i) loop_err = std::fmax(loop_err, std::fabs(out[i] - in[i]));
        check("alt passes live on even steps", live_err < 0.01);
        check("alt repeats on odd steps", loop_err > 0.1);
    }

    // Four bars at 60 BPM is longer than the ring: it halves instead of reading junk.
    {
        opxy::i32 params[8] = {pick(6, 7), pick(0, 8), kFull, kFull, 0};
        opxy::Transport slow{600u, 0u, false};
        tapelite::initialize(state);
        std::vector<double> out;
        run(state, params, slow, true, 9000, out);
        params[1] = pick(1, 8);
        out.clear();
        run(state, params, slow, false, 400, out);
        check("long sizes stay bounded", peak(out, 0, out.size()) < 0.6 && rms(out, 0, out.size()) > 0.05);
    }

    // Clicks: a sweeping sine through Hold for 40 s at 1 bar, 120 BPM, then
    // Gallop at 1:16. The kit 006 build kept recording while latched, so after
    // about 10 s the write head spliced live audio into the loop. Count output
    // steps larger than four times the steepest step of the input.
    {
        const int sizes[2] = {4, 0}, patterns[2] = {1, 7};
        for (int t = 0; t < 2; ++t) {
            opxy::i32 params[8] = {pick(sizes[t], 7), pick(0, 8), kFull, kFull, 0};
            tapelite::initialize(state);
            opxy::i32 left[opxy::block_frames], right[opxy::block_frames];
            double phase = 0, prev = 0, worst = 0, slope = 0;
            long clicks = 0;
            for (int b = 0; b < 27000; ++b) {
                if (b == 1500) params[1] = pick(patterns[t], 8);
                for (unsigned i = 0; i < opxy::block_frames; ++i) {
                    const double hz = 200.0 + 150.0 * std::sin(b * 0.0007);
                    phase += 6.283185307 * hz / 44100.0;
                    left[i] = right[i] = static_cast<opxy::i32>(0.3 * std::sin(phase) * kFull);
                    slope = std::fmax(slope, 0.3 * 6.283185307 * hz / 44100.0);
                }
                tapelite::process(state, opxy::Buffer{words, kCount}, stopped, left, right, params);
                for (unsigned i = 0; i < opxy::block_frames; ++i) {
                    const double v = left[i] / 2147483648.0, d = std::fabs(v - prev);
                    prev = v;
                    if (b < 1500) continue;
                    worst = std::fmax(worst, d);
                    if (d > 4.0 * slope) ++clicks;
                }
            }
            std::printf("tape loop %s: worst step %.4f (input slope %.4f), clicks %ld\n",
                        t ? "gallop 1:16" : "hold 1 bar", worst, slope, clicks);
            check("latched loops have no clicks", clicks == 0);
        }
    }

    // Fidelity: a bright 9 kHz tone in Hold must come back as the same tone.
    // Kit 006 stored the loop at half rate (pair average, linear playback),
    // which turns 9 kHz into aliased grit. Compare the loop to the input one
    // beat earlier, away from the seams.
    // Kit 008: also at device-like quiet send levels. Kit 007 kept 16 bits per
    // sample, so a -80 dBFS send came back as one or two bit steps on the
    // device (silent or gritty) while loud host tests passed.
    for (double amplitude : {0.3, 0.3 / 256.0, 0.3 / 4096.0}) {
        opxy::i32 params[8] = {pick(2, 7), pick(0, 8), kFull, kFull, 0};
        tapelite::initialize(state);
        opxy::i32 left[opxy::block_frames], right[opxy::block_frames];
        std::vector<double> in, out;
        long t = 0;
        for (int b = 0; b < 3000; ++b) {
            if (b == 700) params[1] = pick(1, 8);
            for (unsigned i = 0; i < opxy::block_frames; ++i, ++t) {
                left[i] = right[i] = static_cast<opxy::i32>(amplitude * std::sin(6.283185307 * 9000.0 * t / 44100.0) * kFull);
                in.push_back(left[i] / 2147483648.0);
            }
            tapelite::process(state, opxy::Buffer{words, kCount}, stopped, left, right, params);
            for (unsigned i = 0; i < opxy::block_frames; ++i) out.push_back(left[i] / 2147483648.0);
        }
        const size_t from = 700 * 64 + 30000, to = from + 15000;
        // The loop is one beat (22050 samples); allow a small offset.
        double best_full = 1e9;
        for (size_t k = 22050 - 64; k <= 22050 + 64; ++k) {
            double full = 0;
            for (size_t n = from; n < to; ++n) full += (out[n] - in[n - k]) * (out[n] - in[n - k]);
            best_full = std::fmin(best_full, full);
        }
        const double err = std::sqrt(best_full / 15000.0) / (amplitude * 0.7071);
        std::printf("tape loop 9 kHz at %.1f dBFS: loop error %.6f of the signal\n", 20.0 * std::log10(amplitude), err);
        check("loop playback is the recorded audio", err < 0.001);
    }

    // No buffer: silence.
    {
        opxy::i32 params[8] = {pick(2, 7), pick(1, 8), kFull, kFull, 0};
        tapelite::initialize(state);
        std::vector<double> out;
        run(state, params, stopped, true, 10, out, nullptr, 0);
        check("no buffer is silent", peak(out, 0, out.size()) == 0.0);
    }

    if (failures) std::printf("%d tape loop checks failed\n", failures);
    return failures ? 1 : 0;
}
