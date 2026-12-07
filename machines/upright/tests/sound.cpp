#include "../engine.cpp"
#include <cmath>
#include <cstdio>

// Upright Bass sound: play mode tracks the keyboard pitch and slides between
// held notes; pattern mode plays each key's line locked to the tempo (75, 88
// and 120 BPM checked against the line), the Key moves the line's pitch, the
// output never clips at any extreme, and the clock follows the song transport.
namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
const unsigned kMaxBlocks = 4200;
opxy::i32 out[64 * kMaxBlocks];
void check(const char* what, bool ok) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
double hz(int note) { return 440.0 * std::pow(2.0, (note - 69) / 12.0); }
opxy::u32 increment(double f) { return opxy::u32(f / 44100.0 * 4294967296.0); }
opxy::i32 q(double v) { return v >= 1 ? kFull : opxy::i32(v * 2147483648.0); }
struct Setup { double tone = 0.5, pluck = 0.5, slide = 0.3, level = 1, mode = 0, key = 0, feel = 0.5, decay = 0.6; };
// Key k: 0..11 major, 12..23 minor (Mode picks the scale since kit 014).
opxy::i32 key_slot(int k) { return q((k % 12 + 0.5) / 12.0); }
opxy::i32 mode_slot(double mode, int k) { return mode == 0 ? 0 : q(k >= 12 ? 2.5 / 3.0 : 1.5 / 3.0); }

struct Rig {
    upright::Voice v{};
    upright::Shared s{};
    opxy::i32 p[8];
    opxy::Transport t{880, 0, false};
    double ticks = 0;
    Rig(const Setup& u) {
        upright::initialize(v, s, 3);
        upright::start(v, s, 3);
        const double x[8] = {u.tone, u.pluck, u.slide, u.level, u.mode, 0, u.feel, u.decay};
        for (int i = 0; i < 8; ++i) p[i] = q(x[i]);
        p[5] = key_slot(int(u.key));
        p[4] = mode_slot(u.mode, int(u.key));
    }
    void run(double f, unsigned from, unsigned blocks) {
        opxy::u32 pitch[64];
        for (auto& x : pitch) x = increment(f);
        for (unsigned b = from; b < from + blocks; ++b) {
            t.ticks96 = opxy::u32(ticks);
            upright::render(v, s, 3, out + b * 64, p, pitch, t);
            ticks += 64.0 * t.bpm_x10 / 10.0 / 60.0 * 96.0 / 44100.0;
        }
    }
};
// Pitch by autocorrelation over 8192 samples from `at`.
double pitch_at(unsigned at) {
    static double r[1700];
    double best = 0;
    for (int L = 20; L < 1700; ++L) {
        double a = 0, b = 0, c = 0;
        for (unsigned i = at; i < at + 8192; ++i) { a += double(out[i]) * out[i + L]; b += double(out[i]) * out[i]; c += double(out[i + L]) * out[i + L]; }
        r[L] = a / std::sqrt(b * c + 1);
        if (r[L] > best) best = r[L];
    }
    for (int L = 21; L < 1699; ++L)
        if (r[L] > 0.9 * best && r[L] >= r[L - 1] && r[L] >= r[L + 1]) {
            const double d = r[L - 1] - 2 * r[L] + r[L + 1];
            return 44100.0 / (L + (d ? 0.5 * (r[L - 1] - r[L + 1]) / d : 0));
        }
    return 0;
}
opxy::i32 peak(unsigned n) {
    opxy::i32 m = 0;
    for (unsigned i = 0; i < n; ++i) { const opxy::i32 a = out[i] < 0 ? -out[i] : out[i]; if (a > m) m = a; }
    return m;
}
bool near(double got, double want, double cents) { return got > 0 && std::fabs(1200 * std::log2(got / want)) < cents; }
}

int main() {
    // Play mode: chromatic across the range.
    for (int note = 28; note <= 64; note += 9) {
        Setup u;
        Rig r(u);
        r.run(hz(note), 0, 400);
        const double f = pitch_at(4410);
        if (!near(f, hz(note), 15)) std::printf("note %d got %.2f want %.2f\n", note, f, hz(note));
        check("play pitch", near(f, hz(note), 15));
        check("one pluck", r.v.plucks == 1);
    }
    // Legato: a new pitch while held slides there without a new pluck.
    {
        Setup u;
        u.slide = 0.8;
        Rig r(u);
        r.run(hz(40), 0, 300);
        r.run(hz(45), 300, 1200);
        const double mid = pitch_at(300 * 64 + 400), end = pitch_at(300 * 64 + 22050);
        check("legato no pluck", r.v.plucks == 1);
        check("legato lands", near(end, hz(45), 15));
        check("legato slides", mid > hz(40) * 1.005 && mid < hz(45) * 0.995);
    }
    // Pattern mode: timing at 75, 88 and 120 BPM. Over four bars the line's
    // notes all sound (4 cycles of 768 ticks) and the first pluck of bar 3
    // lands on the bar within the bass's few milliseconds of lay-back.
    const unsigned tempi[3] = {750, 880, 1200};
    for (unsigned ti = 0; ti < 3; ++ti) {
        for (int key = 0; key < 12; ++key) {
            Setup u;
            u.mode = 1;
            u.feel = 0;
            Rig r(u);
            r.t.bpm_x10 = tempi[ti];
            const double bar = 768.0 / 96.0 * 60.0 / (tempi[ti] / 10.0) * 44100.0;  // one line, two bars
            const unsigned blocks = unsigned(2 * bar / 64);
            const opxy::u32 before = r.v.plucks;
            // Render block by block and note the block of every new pluck.
            unsigned first_after = 0;
            for (unsigned b = 0; b < blocks; ++b) {
                const opxy::u32 n = r.v.plucks;
                r.run(hz(60 + key), 0, 1);
                if (r.v.plucks != n && !first_after && b * 64 + 64 > bar) first_after = b * 64;
            }
            const upright::Line& l = upright::kLines[key];
            const unsigned want = 2 * l.count;
            if (r.v.plucks - before != want)
                std::printf("bpm %u key %d plucks %u want %u\n", tempi[ti], key, r.v.plucks - before, want);
            check("pattern note count", r.v.plucks - before == want);
            check("bar line", first_after + 64 >= unsigned(bar) && first_after < unsigned(bar) + 64 + 441);
        }
    }
    // Key: the same line in C and in G. Roots sit from E1 to D#2, so G is a
    // fourth below C (G1 against C2).
    {
        Setup u;
        u.mode = 1;
        Rig a(u);
        a.run(hz(60 + 7), 0, 300);  // G key on the keyboard: a long-note line
        const double fc = pitch_at(6000);
        u.key = 7;
        Rig b(u);
        b.run(hz(60 + 7), 0, 300);
        const double fg = pitch_at(6000);
        check("key moves pitch", fc > 0 && fg > 0 && std::fabs(1200 * std::log2(fg / fc) + 500) < 20);
        u.key = 12 + 9;  // A minor root sits at A1 on the first note
        Rig m(u);
        m.run(hz(60 + 6), 0, 300);  // F#: Dilla line, root first and long
        check("minor key root", near(pitch_at(6000), hz(33), 15));
    }
    // No clipping: every extreme setting, held for a while, stays under the kit 019 0.891 ceiling.
    opxy::i32 worst = 0;
    for (int k = 0; k < 256; ++k) {
        Setup u;
        double* x[8] = {&u.tone, &u.pluck, &u.slide, &u.level, &u.mode, &u.key, &u.feel, &u.decay};
        for (int i = 0; i < 8; ++i) *x[i] = (k >> i & 1) ? 1 : 0;
        if (u.key) u.key = 23;
        Rig r(u);
        r.t.bpm_x10 = opxy::u32(750 + (k % 3) * 225);
        r.run(hz(28 + (k % 5) * 9), 0, 2000);
        const opxy::i32 m = peak(2000 * 64);
        if (m > worst) worst = m;
    }
    check("no clipping", worst <= 1913400192);
    // Kit 014 loudness floor: a held default note is above 0.085 of half
    // scale RMS. Kit 019 raised the level about 10 dB and each voice now
    // ends in a soft knee under 0.891 of full scale.
    {
        Setup u;
        Rig r(u);
        r.run(hz(45), 0, 1380);
        double a = 0;
        for (unsigned i = 0; i < 64 * 690; ++i) a += double(out[i]) * out[i];
        const double level = std::sqrt(a / (64 * 690)) / 1073741824.0;
        check("as loud as the stock-matched engines", level > 0.085);
        check("voice stays under the 0.891 ceiling", worst <= 1913400192);
        std::printf("upright held RMS %.3f of half scale\n", level);
    }
    // Transport lock: starting mid-song, the line picks up where the song is.
    {
        Setup u;
        u.mode = 1;
        Rig r(u);
        r.t.playing = true;
        r.ticks = 384 + 10;
        r.run(hz(61), 0, 4);
        check("transport seek", r.v.event > 0 && r.v.event < upright::kLines[1].count);
    }
    std::printf("upright sound %s (worst peak %.2f of half scale)\n", failures ? "FAILED" : "ok", worst / 1073741824.0);
    return failures ? 1 : 0;
}
