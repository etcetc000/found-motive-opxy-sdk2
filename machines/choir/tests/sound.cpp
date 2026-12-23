#include "../engine.cpp"
#include <cmath>
#include <cstdio>
#include <cstring>

// Choir sound: pitched and stable, under the kit 019 ceiling (0.891 full scale), register by pitch, vowels
// differ, onsets vary on a repeated chord, Fill adds singers up to eight and
// shares them between held notes, consonants shape the onset.
namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
void check(const char* what, bool ok) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
opxy::u32 increment(double note) { return opxy::u32(440.0 * std::pow(2.0, (note - 69) / 12.0) / 44100.0 * 4294967296.0); }
opxy::i32 q(double v) { return v >= 1 ? kFull : opxy::i32(v * 2147483648.0); }
struct Params { double vib = 0.3, cons = 0, vowel = 0, space = 0.3, fill = 0, vary = 0.35, human = 0.4, level = 0.8; };
void fill_p(opxy::i32* p, const Params& k) {
    const double v[8] = {k.vib, k.cons, k.vowel, k.space, k.fill, k.vary, k.human, k.level};
    for (int i = 0; i < 8; ++i) p[i] = q(v[i]);
}
fmchoir::Voice voices[8];
fmchoir::Shared shared;
opxy::u32 owner_step = 1;  // owners are stock voice ids plus one; any spacing
const unsigned kMax = 1600;
opxy::i32 out[8][64 * kMax];
opxy::i32 mixed[64 * kMax];
// Plays a chord (all notes at once) for `blocks`, summing into mixed.
void chord(const double* notes, int count, const Params& k, unsigned blocks, bool fresh_shared = false) {
    if (fresh_shared) std::memset(&shared, 0, sizeof shared);
    opxy::i32 p[8]; fill_p(p, k);
    for (int v = 0; v < count; ++v) {
        std::memset(&voices[v], 0, sizeof voices[v]);
        fmchoir::initialize(voices[v], shared, opxy::u32(v) * owner_step + 1u);
        fmchoir::start(voices[v], shared, opxy::u32(v) * owner_step + 1u);
    }
    std::memset(mixed, 0, sizeof mixed);
    for (unsigned b = 0; b < blocks; ++b)
        for (int v = 0; v < count; ++v) {
            opxy::u32 pitch[64];
            for (auto& x : pitch) x = increment(notes[v]);
            fmchoir::render(voices[v], shared, opxy::u32(v) * owner_step + 1u, out[v] + b * 64, p, pitch);
            for (int i = 0; i < 64; ++i) mixed[b * 64 + i] += out[v][b * 64 + i] / 4;
        }
    // Retire the voices so the next chord starts clean.
    for (int v = 0; v < count; ++v) fmchoir::destroy(voices[v], shared, opxy::u32(v) * owner_step + 1u);
}
unsigned singing(const fmchoir::Voice& v) { unsigned n = 0; for (auto& g : v.singer) n += g.on == 1; return n; }
opxy::i32 peak(const opxy::i32* x, unsigned n) { opxy::i32 m = 0; for (unsigned i = 0; i < n; ++i) { opxy::i32 a = x[i] < 0 ? -x[i] : x[i]; if (a > m) m = a; } return m; }
double rms(const opxy::i32* x, unsigned n) { double a = 0; for (unsigned i = 0; i < n; ++i) a += double(x[i]) * x[i]; return std::sqrt(a / n); }
// Fundamental by autocorrelation over a window, Hz.
double pitch_of(const opxy::i32* x, unsigned n) {
    double best = 0; unsigned lag_best = 0;
    for (unsigned lag = 40; lag < 1200; ++lag) {
        double c = 0, e = 0;
        for (unsigned i = 0; i + lag < n; ++i) { c += double(x[i]) * x[i + lag]; e += double(x[i + lag]) * x[i + lag]; }
        c /= std::sqrt(e + 1);
        if (c > best * 1.02) { best = c; lag_best = lag; }
    }
    return lag_best ? 44100.0 / lag_best : 0;
}
// Level of the harmonic nearest hz, for a note of f0 Hz.
double band(const opxy::i32* x, unsigned n, double f0, double hz) {
    const double h = f0 * std::floor(hz / f0 + 0.5), w = 2 * 3.14159265358979323846 * h / 44100;
    double re = 0, im = 0;
    for (unsigned i = 0; i < n; ++i) { re += x[i] * std::cos(w * i); im += x[i] * std::sin(w * i); }
    return std::sqrt(re * re + im * im);
}
// Spectral centroid proxy: first-difference RMS over RMS.
[[maybe_unused]] double bright(const opxy::i32* x, unsigned n) {
    double a = 0, d = 0;
    for (unsigned i = 1; i < n; ++i) { a += double(x[i]) * x[i]; const double y = double(x[i]) - x[i - 1]; d += y * y; }
    return std::sqrt(d / (a + 1));
}
}

// Compare with a voice that recomputes every filter on every block.
bool exact_formants() {
    fmchoir::Voice cached{}, reference{};
    fmchoir::Shared a{}, b{};
    fmchoir::initialize(cached, a, 1);
    fmchoir::initialize(reference, b, 1);
    opxy::i32 x[64], y[64], p[8];
    opxy::u32 pitch[64];
    Params k;
    k.fill = 1;
    for (unsigned block = 0; block < 2400; ++block) {
        if (block % 400 == 0) {
            fmchoir::start(cached, a, 1);
            fmchoir::start(reference, b, 1);
            k.cons = (block / 400) * 0.2;
            k.vowel = 1 - k.cons;
        }
        k.vib = block < 800 ? 0 : 1;
        k.human = k.vib;
        k.fill = block % 400 < 100 ? 0 : 1;
        fill_p(p, k);
        for (auto& value : pitch) value = increment(block < 1200 ? 57 : 36 + (block % 300) * 0.2);
        for (auto& singer : reference.singer) singer.tuned_midi = 255;
        fmchoir::render(cached, a, 1, x, p, pitch);
        fmchoir::render(reference, b, 1, y, p, pitch);
        if (std::memcmp(x, y, sizeof x)) return false;
    }
    return true;
}

int main() {
    check("reuse preserves formants across pitch, fill and onset changes", exact_formants());
    Params k; k.vib = 0; k.human = 0; k.vary = 0;
    double one[1] = {57};
    chord(one, 1, k, 800, true);
    const opxy::i32 pk = peak(out[0], 800 * 64);
    const double hz = pitch_of(out[0] + 400 * 64, 8192);
    std::printf("A3 single: peak %d, pitch %.1f Hz, rms %.0f\n", pk, hz, rms(out[0] + 400 * 64, 8192));
    check("audible", pk > (1 << 26));
    check("under the 0.891 ceiling", pk <= 1913400192);
    check("A3 pitch", std::fabs(hz - 220) < 4 || std::fabs(hz - 110) < 2);
    // Registers: a low note gets a low singer, a high note a high one.
    double low[1] = {42}, high[1] = {79};
    chord(low, 1, k, 4, true); const unsigned t_low = voices[0].singer[0].type;
    chord(high, 1, k, 4, true); const unsigned t_high = voices[0].singer[0].type;
    std::printf("singer for F#2 %u, for G5 %u\n", t_low, t_high);
    check("bass sings low", t_low <= 1);
    check("soprano sings high", t_high >= 6);
    // A chord in one register spreads over several singers.
    double triad[3] = {60, 64, 67};
    chord(triad, 3, k, 4, true);
    check("chord spread over singers", voices[0].singer[0].type != voices[1].singer[0].type &&
                                       voices[1].singer[0].type != voices[2].singer[0].type);
    // Vowels: a is brighter (high F1, F2) than u.
    Params a = k; a.vowel = 0; Params u = k; u.vowel = 1;
    chord(one, 1, a, 400, true); const double ba = band(out[0] + 200 * 64, 8192, 220, 1100) / band(out[0] + 200 * 64, 8192, 220, 330);
    chord(one, 1, u, 400, true); const double bu = band(out[0] + 200 * 64, 8192, 220, 1100) / band(out[0] + 200 * 64, 8192, 220, 330);
    std::printf("1100/330 Hz a %.3f u %.3f\n", ba, bu);
    check("a opens higher formants than u", ba > bu * 2);
    // Variation: the same chord twice, Vary up, sounds different, and every
    // singer picks a vowel and consonant within reach of the knobs.
    Params v = k; v.vary = 0.5; v.cons = 0.5; v.vowel = 0.5; v.human = 0.4;
    static opxy::i32 first[64 * 300];
    unsigned same_picks = 0, picks = 0, out_of_reach = 0;
    int prev_vowel[3] = {-1, -1, -1}; unsigned prev_cons[3] = {9, 9, 9};
    for (int take = 0; take < 6; ++take) {
        chord(triad, 3, v, 300, take == 0);
        if (take == 0) std::memcpy(first, mixed, sizeof first);
        if (take == 1) {
            double d = 0, e = 0;
            for (unsigned i = 0; i < 64 * 300; ++i) { const double x = double(first[i]) - mixed[i]; d += x * x; e += double(first[i]) * first[i]; }
            std::printf("repeat chord difference %.3f of its energy\n", d / e);
            check("repeat chord differs", d / e > 0.05);
        }
        for (int n = 0; n < 3; ++n) {
            const fmchoir::Singer& g = voices[n].singer[0];
            ++picks;
            if (g.vowel == prev_vowel[n] && g.consonant == prev_cons[n]) ++same_picks;
            prev_vowel[n] = g.vowel; prev_cons[n] = g.consonant;
            if (g.vowel < 2048 - 1100 || g.vowel > 2048 + 1100) ++out_of_reach;
            if (g.consonant < 1 || g.consonant > 5) ++out_of_reach;
        }
    }
    std::printf("picks %u, repeated %u, out of reach %u\n", picks, same_picks, out_of_reach);
    check("no repeated picks on repeated chords", same_picks == 0);
    check("picks stay near the knobs", out_of_reach == 0);
    // Vary at zero: picks are the knob itself.
    Params still = k; still.vowel = 0.25;
    chord(triad, 3, still, 4, true);
    check("vary zero picks the knob", voices[0].singer[0].vowel == voices[1].singer[0].vowel && voices[0].singer[0].consonant == 0);
    // Consonant m: the onset starts closed and quiet, then opens.
    Params m = k; m.cons = 0.1;
    chord(one, 1, m, 200, true);
    const double closed = rms(out[0] + 64, 1024), open = rms(out[0] + 100 * 64, 1024);
    std::printf("m onset rms %.0f then %.0f (consonant %u)\n", closed, open, voices[0].singer[0].consonant);
    check("consonant opens", voices[0].singer[0].consonant == 1 && closed < open * 0.7);
    // Fill: 0 sings only the pressed notes; three keys at about 0.4 sing five; full is eight.
    Params f = k;
    const double fills[3] = {0.0, 0.4, 1.0};
    for (double fill : fills) {
        f.fill = fill;
        chord(triad, 3, f, 60, true);
        unsigned total = 0; for (int n = 0; n < 3; ++n) total += singing(voices[n]);
        std::printf("fill %.1f, 3 keys: %u singers\n", fill, total);
        check(fill == 0 ? "fill 0 only pressed" : fill < 0.5 ? "fill 0.4 five" : "fill full eight",
              total == (fill == 0 ? 3u : fill < 0.5 ? 5u : 8u));
    }
    f.fill = 1;
    chord(one, 1, f, 300, true);
    std::printf("fill full, 1 key: %u singers, peak %d\n", singing(voices[0]), peak(out[0], 300 * 64));
    check("one key full choir", singing(voices[0]) == 8);
    check("full choir under the 0.891 ceiling", peak(out[0], 300 * 64) <= 1913400192);
    bool registers = false;
    for (unsigned s = 1; s < 8; ++s) if (voices[0].singer[s].interval == -1200 && voices[0].singer[s].type < voices[0].singer[0].type) registers = true;
    check("fill adds a lower singer an octave down", registers);
    double eight[8] = {48, 52, 55, 60, 64, 67, 72, 76};
    chord(eight, 8, f, 60, true);
    unsigned total = 0; for (int n = 0; n < 8; ++n) total += singing(voices[n]);
    check("8 keys full fill stays at 8 singers", total == 8);
    // Owner ids are stock voice ids: wide apart ones still share one cap.
    owner_step = 5;
    double four[4] = {48, 55, 64, 72};
    chord(four, 4, f, 60, true);
    total = 0; for (int n = 0; n < 4; ++n) total += singing(voices[n]);
    std::printf("4 keys, wide owner ids, fill full: %u singers\n", total);
    check("cap holds with any owner ids", total == 8);
    owner_step = 1;
    // Extremes stay finite and bounded.
    Params x; x.vib = 1; x.cons = 1; x.vowel = 1; x.space = 1; x.fill = 1; x.vary = 1; x.human = 1; x.level = 1;
    double ends[2] = {28, 96};
    chord(ends, 2, x, 400, true);
    check("extremes bounded", peak(out[0], 400 * 64) <= 1913400192 && peak(out[1], 400 * 64) <= 1913400192);
    std::printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
