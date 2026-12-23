#include <cstring>
// Host checks for Cloud: silence on empty regions, bounded peaks, pitch
// tracking, freeze holding the playhead, smooth (click-free) output, stereo
// spray, and a rough per-block instruction estimate.
#include "../sample.cpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static const unsigned kRate = 44100;
static opxy::i16 g_data[kRate * 2];
static opxy::i32 g_out[128 * 2000];

static opxy::i32 q(double v) { return opxy::i32(v * 2147483647.0); }
// Kit 010: grain controls live in the pad word; pitch is the live slot 0 offset.
static opxy::PadSettings g_pad;
static bool g_reverse;
static unsigned r(double v, unsigned top) { return unsigned(v * top + 0.5); }
static void params(opxy::i32 p[8], double pos, double size, double dens, double spray, double pitch, bool freeze, double smear) {
    for (int i = 0; i < 7; ++i) p[i] = 0x40000000;
    p[0] = q(pitch);
    p[7] = 0x7fffffff;
    cloudpad::Pad pad = {r(pos, 15), r(size, 15), r(dens, 7), r(spray, 3), r(smear, 3), freeze};  // smear: shimmer
    g_pad = cloudpad::pack(pad);
}

static unsigned render(cloudpad::Voice& v, const opxy::SampleView&, const opxy::i32* p, unsigned blocks,
                       opxy::u32 inc, unsigned begin, unsigned end, opxy::u32 channels = 2) {
    opxy::u32 pitch[64];
    for (auto& x : pitch) x = inc;
    for (unsigned b = 0; b < blocks; ++b) {
        opxy::SampleBlock block{};
        block.output = g_out + b * 64 * channels;
        block.parameters = p;
        block.pitch = pitch;
        block.region.begin = begin;
        block.region.end = end;
        block.region.level = 1u << 27;
        block.region.reverse = g_reverse;
        block.settings = g_pad;
        block.output_channels = channels;
        // Page 7 plays from the pad's key: the played octave arrives as drum transpose.
        block.drum_transpose = inc == cloudpad::kC4 * 2 ? 12 : 0;
        cloudpad::render_sample(v, block);
    }
    return blocks * 64;
}

// Zero-crossing frequency estimate on the left channel.
static double freq(unsigned frames, unsigned from) {
    unsigned c = 0;
    for (unsigned i = from + 1; i < frames; ++i)
        if ((g_out[2 * (i - 1)] < 0) != (g_out[2 * i] < 0)) ++c;
    return c * 0.5 * kRate / (frames - from);
}

int main() {
    int fails = 0;
    auto check = [&](bool ok, const char* what) { std::printf("%s: %s\n", ok ? "ok" : "FAIL", what); if (!ok) ++fails; };
    for (unsigned i = 0; i < kRate * 2; ++i) g_data[i] = opxy::i16(std::sin(2 * 3.141592653589793 * 220.0 * i / kRate) * 30000);
    opxy::SampleView view{g_data, kRate * 2, kRate, 1};
    cloudpad::Voice v;
    opxy::i32 p[8];

    // Reuse the same voice with different sample rates and the default rate.
    const unsigned rates[] = {22050, 48000, 96000, 0};
    bool rate_ok = true;
    for (unsigned rate : rates) {
        opxy::SampleView source{g_data, kRate * 2, rate, 1};
        cloudpad::initialize(v, source);
        cloudpad::start(v);
        params(p, 0, 0, 0, 0, 0.5, false, 0);
        render(v, source, p, 4, cloudpad::kC4, 0, kRate * 2);
        const auto expected = cloudpad::div_q16(rate ? rate : kRate, kRate);
        rate_ok &= v.head == ((expected >> 2) * 256 >> 16);
    }
    check(rate_ok, "the playhead follows the rate of each new sample");

    cloudpad::initialize(v, view);
    bool windows_ok = true;
    for (unsigned size = 0; size < 16; ++size) {
        cloudpad::start(v);
        params(p, 0, size / 15.0, 1, 0, 0.5, true, 0);
        render(v, view, p, 1, cloudpad::kC4, 0, kRate * 2);
        const unsigned frames = cloudpad::kSizeMs[size] * 441u / 10u;
        windows_ok &= v.grain[0].left == frames - 64 && v.grain[0].phase_inc == 0xffffffffu / frames;
    }
    check(windows_ok, "all grain lengths retain the original window phase step");
    cloudpad::start(v);
    render(v, view, p, 1, cloudpad::kC4, 0, 500);
    const auto& short_grain = v.grain[0];
    check(short_grain.active && short_grain.left + 64 < 500 &&
          short_grain.phase_inc == 0xffffffffu / (short_grain.left + 64u),
          "a short region uses the actual grain length");

    params(p, 0.2, 0.5, 0.5, 0, 0.5, false, 0);
    cloudpad::initialize(v, view);
    render(v, view, p, 10, cloudpad::kC4, 100, 120);
    bool silent = true;
    for (unsigned i = 0; i < 1280; ++i) silent &= g_out[i] == 0;
    check(silent, "empty region is silent");

    // Peak and smoothness at heavy density and spray, on a 55 Hz sine so
    // any grain edge discontinuity stands far above the signal's own slope.
    for (unsigned i = 0; i < kRate * 2; ++i) g_data[i] = opxy::i16(std::sin(2 * 3.141592653589793 * 55.0 * i / kRate) * 30000);
    params(p, 0.3, 0.3, 1.0, 1.0, 0.5, false, 0.5);
    cloudpad::start(v);
    unsigned n = render(v, view, p, 1400, cloudpad::kC4, 0, kRate * 2);
    long long peak = 0, jump = 0;
    for (unsigned i = 1; i < n; ++i) {
        long long a = std::llabs(g_out[2 * i]);
        if (a > peak) peak = a;
        long long d = std::llabs((long long)g_out[2 * i] - g_out[2 * (i - 1)]);
        if (d > jump) jump = d;
    }
    std::printf("  peak %lld, max step %lld\n", peak, jump);
    check(peak <= (1ll << 30) && peak > (1ll << 24), "peak within half scale and audible");
    // Eight grains of a 55 Hz sine, sprayed up an octave, move under 1/20 of half scale per sample.
    check(jump < (1ll << 30) / 8, "no clicks (largest sample step under 1/8 of half scale)");

    for (unsigned i = 0; i < kRate * 2; ++i) g_data[i] = opxy::i16(std::sin(2 * 3.141592653589793 * 220.0 * i / kRate) * 30000);
    // Pitch: C4 increment keeps 220 Hz, C5 doubles it.
    params(p, 0.3, 0.5, 0.5, 0, 0.5, false, 0);
    cloudpad::start(v);
    n = render(v, view, p, 700, cloudpad::kC4, 0, kRate * 2);
    double f1 = freq(n, 8000);
    cloudpad::start(v);
    n = render(v, view, p, 700, cloudpad::kC4 * 2, 0, kRate * 2);
    double f2 = freq(n, 8000);
    std::printf("  C4 %.1f Hz, C5 %.1f Hz\n", f1, f2);
    check(std::fabs(f1 - 220) < 6 && std::fabs(f2 - 440) < 10, "keyboard pitch tracks");
    params(p, 0.3, 0.5, 0.5, 0, 1.0, false, 0);
    cloudpad::start(v);
    n = render(v, view, p, 700, cloudpad::kC4, 0, kRate * 2);
    double f3 = freq(n, 8000);
    std::printf("  pitch +12: %.1f Hz\n", f3);
    check(std::fabs(f3 - 440) < 10, "pitch control +12 semitones");

    // Freeze holds the playhead; scan moves it.
    params(p, 0.1, 0.5, 0.5, 0, 0.5, true, 0);
    cloudpad::start(v);
    render(v, view, p, 300, cloudpad::kC4, 0, kRate * 2);
    check(v.head == 0, "freeze holds the playhead");
    params(p, 0.1, 0.5, 0.5, 0, 0.5, false, 0);
    cloudpad::start(v);
    render(v, view, p, 300, cloudpad::kC4, 0, kRate * 2);
    std::printf("  scan head after 300 blocks: %u (expect %u)\n", v.head, 300u * 16);
    check(v.head > 300u * 16 - 64 && v.head <= 300u * 16, "scan moves at a quarter speed");

    // Spray spreads grains across the stereo field.
    params(p, 0.3, 0.2, 1.0, 1.0, 0.5, false, 0);
    cloudpad::start(v);
    n = render(v, view, p, 700, cloudpad::kC4, 0, kRate * 2);
    double diff = 0, sum = 0;
    for (unsigned i = 0; i < n; ++i) { diff += std::fabs(double(g_out[2 * i]) - g_out[2 * i + 1]); sum += std::fabs(double(g_out[2 * i])); }
    std::printf("  stereo difference ratio %.3f\n", diff / sum);
    check(diff / sum > 0.2, "spray pans grains");

    // Reverse and tiny region stay in bounds (ASan-friendly run).
    params(p, 1.0, 1.0, 1.0, 1.0, 1.0, false, 1.0);
    cloudpad::start(v);
    render(v, view, p, 300, cloudpad::kC4 * 8, 1000, 1100);
    check(true, "short region at max pitch and size stays in bounds");

    // Reverse and a stereo source at the region edges (bounds under ASan).
    {
        opxy::SampleView st{g_data, kRate, kRate, 2};
        params(p, 1.0, 1.0, 1.0, 1.0, 1.0, false, 1.0);
        cloudpad::initialize(v, st);
        opxy::u32 pitch[64];
        for (auto& x : pitch) x = cloudpad::kC4 * 3;
        long long peak2 = 0;
        for (unsigned b = 0; b < 400; ++b) {
            opxy::SampleBlock block{};
            block.output = g_out;
            block.parameters = p;
            block.pitch = pitch;
            block.region.begin = 0;
            block.region.end = kRate;
            block.region.level = 1u << 27;
            block.region.reverse = true;
            block.settings = g_pad;
            block.output_channels = 2;
            cloudpad::render_sample(v, block);
            for (unsigned i = 0; i < 128; ++i) if (std::llabs(g_out[i]) > peak2) peak2 = std::llabs(g_out[i]);
        }
        check(peak2 > 0 && peak2 <= (1ll << 30), "reverse stereo source plays in bounds");
        cloudpad::initialize(v, view);
    }


    // Reverse scans the playhead backward from the start.
    params(p, 0.1, 0.5, 0.5, 0, 0.5, false, 0);
    g_reverse = true;
    cloudpad::start(v);
    render(v, view, p, 10, cloudpad::kC4, 0, kRate * 2);
    g_reverse = false;
    std::printf("  reverse head after 10 blocks: %u (expect %u)\n", v.head, kRate * 2 - 160);
    check(v.head == kRate * 2 - 160, "reverse scans backward");
    // A reverse grain reads the source backward: its read pointer falls.
    {
        params(p, 0.5, 1.0, 0.0, 0, 0.5, true, 0);
        bool ok[2] = {false, false};
        for (int dir = 0; dir < 2; ++dir) {
            g_reverse = dir == 1;
            cloudpad::start(v);
            render(v, view, p, 1, cloudpad::kC4, 0, kRate * 2);
            int g = -1;
            for (unsigned i = 0; i < cloudpad::kGrains; ++i) if (v.grain[i].active) { g = int(i); break; }
            if (g < 0) continue;
            const opxy::i16* before = v.grain[g].ptr;
            render(v, view, p, 1, cloudpad::kC4, 0, kRate * 2);
            ok[dir] = v.grain[g].reverse == g_reverse && (g_reverse ? v.grain[g].ptr < before : v.grain[g].ptr > before);
        }
        g_reverse = false;
        check(ok[0] && ok[1], "reverse grains read backward, forward grains forward");
    }
    // The live reverse slot overrides the pad's direction.
    {
        params(p, 0.1, 0.5, 0.5, 0, 0.5, false, 0);
        p[4] = 0x7fffffff;
        cloudpad::start(v);
        render(v, view, p, 10, cloudpad::kC4, 0, kRate * 2);
        check(v.head == kRate * 2 - 160, "live reverse lock reverses");
    }

    // Pad word: every value decodes and repacks unchanged.
    bool round = true;
    for (unsigned w = 0; w < 65536; ++w) round &= cloudpad::pack(cloudpad::decode(opxy::PadSettings(w))) == w;
    check(round, "pad word round-trips");

    // Drum controls, as the SDK delivers them (knob, direction, pressed, shifted, held).
    {
        opxy::PadSettings w = cloudpad::sample_defaults();
        auto ev = [&](unsigned knob, int dir, bool pressed, bool shifted, bool held) {
            opxy::DrumControl e{knob, dir, pressed, shifted, held};
            cloudpad::drum_control(w, e);
            return cloudpad::decode(w);
        };
        cloudpad::Pad d = cloudpad::decode(w);
        check(d.position == 0 && d.size == 8 && d.density == 5 && d.spray == 1 && d.shimmer == 0 && !d.freeze, "lush defaults");
        check(ev(3, 1, false, false, false).position == 1, "E4 turn moves position");
        check(ev(3, 1, false, false, true).position == 2, "E4 turn while held is a plain turn (no push and turn)");
        check(ev(3, 0, true, false, false).freeze, "E4 press freezes");
        check(!ev(3, 0, true, false, false).freeze, "E4 press again unfreezes");
        check(ev(1, -1, false, true, false).size == 7, "Shift E2 turn sets size");
        check(ev(1, 0, true, true, false).spray == 2, "Shift E2 press steps spray");
        check(ev(2, 1, false, true, false).density == 6, "Shift E3 turn sets density");
        check(ev(2, 0, true, true, false).shimmer == 1, "Shift E3 press steps shimmer");
        for (int i = 0; i < 40; ++i) ev(3, 1, false, false, false);
        check(cloudpad::decode(w).position == 15, "position clamps at 15");
        ev(3, 0, true, false, false);
        d = ev(3, 0, true, true, false);
        check(d.position == 0 && d.size == 8 && d.spray == 1 && d.shimmer == 0 && d.freeze, "Shift E4 press resets, keeping freeze");
        opxy::DrumPanel panel{};
        opxy::SampleRegion region{0, 100, 1u << 27, false, 0};
        opxy::i32 live[8];
        for (auto& x : live) x = 0x40000000;
        live[7] = 0x7fffffff;
        w = 0xffffu;
        cloudpad::drum_panel(w, region, live, panel);
        std::printf("  captions \"%s\" \"%s\"\n", panel.shifted[0], panel.shifted[1]);
        unsigned l0 = 0, l1 = 0;
        while (panel.shifted[0][l0]) ++l0;
        while (panel.shifted[1][l1]) ++l1;
        check(l0 <= 15 && l1 <= 15 && panel.repeat && panel.pitch_cents == 0, "panel captions fit and pads loop");
        opxy::SampleAssignment a{};
        a.replacing = true; a.previous = 0x1234;
        check(cloudpad::sample_assign(a) == 0x1234, "replacing keeps settings");
        a.replacing = false;
        check(cloudpad::sample_assign(a) == cloudpad::sample_defaults(), "new sample gets defaults");
    }

    // Kit 013: the default cloud is far from dry playback. A melody of
    // changing tones: the dry sample and the cloud barely correlate.
    {
        for (unsigned i = 0; i < kRate * 2; ++i) {
            const double f = 110.0 * std::pow(2.0, ((i / 2205) % 12) / 12.0);
            g_data[i] = opxy::i16(std::sin(2 * 3.141592653589793 * f * i / kRate) * 30000);
        }
        g_pad = cloudpad::sample_defaults();
        for (int i = 0; i < 7; ++i) p[i] = 0x40000000;
        p[7] = 0x7fffffff;
        cloudpad::start(v);
        opxy::u32 pitch[64];
        for (auto& x : pitch) x = cloudpad::kC4;
        unsigned most = 0, total = 0, blocks = 0;
        for (unsigned b = 0; b < 1300; ++b) {
            opxy::SampleBlock block{};
            block.output = g_out + b * 128; block.parameters = p; block.pitch = pitch;
            block.region.begin = 0; block.region.end = kRate * 2; block.region.level = 1u << 27;
            block.settings = g_pad; block.output_channels = 2;
            cloudpad::render_sample(v, block);
            unsigned a = 0;
            for (unsigned g = 0; g < cloudpad::kGrains; ++g) a += v.grain[g].active;
            if (b > 100) { if (a > most) most = a; total += a; ++blocks; }
        }
        double xy = 0, xx = 0, yy = 0, lr = 0, ll = 0;
        for (unsigned i = 8820; i < 1300 * 64; ++i) {
            const double x = g_data[i], y = g_out[2 * i];
            xy += x * y; xx += x * x; yy += y * y;
            lr += std::fabs(double(g_out[2 * i]) - g_out[2 * i + 1]); ll += std::fabs(y);
        }
        const double corr = xy / std::sqrt(xx * yy + 1);
        std::printf("  default cloud: dry correlation %.3f, grains at once %.1f avg %u max, stereo %.2f, rms %.0f\n",
                    corr, double(total) / blocks, most, lr / ll, std::sqrt(yy / (1300 * 64 - 8820)));
        check(std::fabs(corr) < 0.3, "default cloud differs strongly from dry playback");
        check(double(total) / blocks >= 5.0 && most >= 6, "grains overlap (5 or more at once by default)");
        check(lr / ll > 0.3, "default cloud is stereo wide");
        check(std::sqrt(yy / (1300 * 64 - 8820)) > 2e7, "default cloud is clearly audible");
        // Density 7: sixteen grains at once.
        cloudpad::Pad dense = cloudpad::decode(g_pad);
        dense.density = 7;
        g_pad = cloudpad::pack(dense);
        most = 0;
        for (unsigned b = 0; b < 600; ++b) {
            opxy::SampleBlock block{};
            block.output = g_out; block.parameters = p; block.pitch = pitch;
            block.region.begin = 0; block.region.end = kRate * 2; block.region.level = 1u << 27;
            block.settings = g_pad; block.output_channels = 2;
            cloudpad::render_sample(v, block);
            unsigned a = 0;
            for (unsigned g = 0; g < cloudpad::kGrains; ++g) a += v.grain[g].active;
            if (a > most) most = a;
        }
        check(most >= 14, "density 7 runs about sixteen grains");
        for (unsigned i = 0; i < kRate * 2; ++i) g_data[i] = opxy::i16(std::sin(2 * 3.141592653589793 * 220.0 * i / kRate) * 30000);
        // Pitch tracks the keys: the pad pitch (stock encoder 1) in semitones
        // and the key's octave (drum transpose) set the grain speed.
        const int semis[5] = {-12, -5, 0, 7, 12};
        bool tracks = true;
        for (int k = 0; k < 5; ++k) {
            params(p, 0.3, 0.6, 0.6, 0, 0.5 + semis[k] / 24.0, true, 0);
            cloudpad::start(v);
            n = render(v, view, p, 500, cloudpad::kC4, 0, kRate * 2);
            const double f = freq(n, 8000), want = 220.0 * std::pow(2.0, semis[k] / 12.0);
            std::printf("  pitch %+d: %.1f Hz (want %.1f)\n", semis[k], f, want);
            tracks &= std::fabs(f / want - 1) < 0.03;
        }
        check(tracks, "pitch tracks the pad pitch in semitones");
        // Shimmer (step 2: octave and twelfth layers) brightens the cloud.
        double bright[2];
        for (int k = 0; k < 2; ++k) {
            params(p, 0.3, 0.6, 0.6, 0, 0.5, true, k ? 0.67 : 0.0);
            cloudpad::start(v);
            n = render(v, view, p, 500, cloudpad::kC4, 0, kRate * 2);
            double d = 0, e = 0;
            for (unsigned i = 8001; i < n; ++i) { const double x = double(g_out[2 * i]) - g_out[2 * i - 2]; d += x * x; e += double(g_out[2 * i]) * g_out[2 * i]; }
            bright[k] = std::sqrt(d / (e + 1));
        }
        std::printf("  brightness plain %.4f shimmer %.4f\n", bright[0], bright[1]);
        check(bright[1] > bright[0] * 1.4, "shimmer adds octave layers");
    }

    // Kit 014: every Shift caption fits in 8 characters so it renders cleanly.
    {
        bool fits = true;
        for (unsigned w = 0; w < 65536; w += 7) {
            opxy::DrumPanel panel = {};
            opxy::SampleRegion saved = {};
            cloudpad::drum_panel(opxy::PadSettings(w), saved, nullptr, panel);
            fits &= std::strlen(panel.shifted[0]) <= 8 && std::strlen(panel.shifted[1]) <= 8;
        }
        check(fits, "Shift captions are at most 8 characters");
    }

    // Rough host timing for the worst case.
    params(p, 0.3, 1.0, 1.0, 1.0, 1.0, false, 1.0);
    cloudpad::start(v);
    auto t0 = std::chrono::steady_clock::now();
    render(v, view, p, 2000, cloudpad::kC4, 0, kRate * 2);
    auto t1 = std::chrono::steady_clock::now();
    std::printf("  host ns per block: %.0f\n", std::chrono::duration<double, std::nano>(t1 - t0).count() / 2000);
    return fails ? 1 : 0;
}
