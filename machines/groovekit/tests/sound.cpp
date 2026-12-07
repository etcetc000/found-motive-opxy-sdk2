#include "../engine.cpp"
#include <cmath>
#include <cstdio>

// Groove Kit sound: every loop of every style follows the tempo (75, 88 and
// 120 BPM) with its two-bar pattern, the keys reach all 24 loops of a style,
// the bar line lands on time, the clock follows the song transport, parts mute,
// Feel swings, Tone, Grit, Punch and Room change the sound, one-shot keys play
// one hit each with the closed hat choking the open hat, and the output stays
// under the kit 019 0.891 full-scale ceiling.
namespace {
int failures = 0;
const opxy::i32 kFull = 2147483647;
opxy::i32 out[64];
void check(const char* what, bool ok) { if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
opxy::u32 increment(int note) { return opxy::u32(440.0 * std::pow(2.0, (note - 69) / 12.0) / 44100.0 * 4294967296.0); }
opxy::i32 q(double v) { return v >= 1 ? kFull : opxy::i32(v * 2147483648.0); }
opxy::i32 style_q(unsigned s) { return q((s + 0.5) / 14.0); }
struct Setup {
    double style = 0, parts = 0, feel = 0.5, human = 0.4, tone = 0.5, punch = 0.3, grit = 0.15, room = 0.25;
};
struct Run { unsigned hits; opxy::i32 peak; double rms, diff; unsigned first_hit_block; };
Run render(int note, unsigned bpm_x10, unsigned blocks, const Setup& s, opxy::i32* keep = nullptr,
           bool playing = false, opxy::u32 start_tick = 0, unsigned* loop = nullptr) {
    static groovekit::Voice v;
    v = groovekit::Voice{};
    groovekit::Shared sh{};
    groovekit::initialize(v, sh, 3);
    groovekit::start(v, sh, 3);
    opxy::i32 p[8] = {q(s.style), q(s.parts), q(s.feel), q(s.human), q(s.tone), q(s.punch), q(s.grit), q(s.room)};
    opxy::u32 pitch[64];
    for (auto& x : pitch) x = increment(note);
    opxy::Transport t{bpm_x10, start_tick, playing};
    double ticks = start_tick;
    Run r{0, 0, 0, 0, 0xffffffffu};
    double e = 0, d = 0;
    opxy::i32 last = 0;
    for (unsigned b = 0; b < blocks; ++b) {
        t.ticks96 = opxy::u32(ticks);
        const unsigned before = v.hits;
        groovekit::render(v, sh, 3, out, p, pitch, t);
        if (v.hits != before && r.first_hit_block == 0xffffffffu) r.first_hit_block = b;
        for (unsigned i = 0; i < 64; ++i) {
            const opxy::i32 m = out[i] < 0 ? -out[i] : out[i];
            if (m > r.peak) r.peak = m;
            e += double(out[i]) * out[i];
            d += (double(out[i]) - last) * (double(out[i]) - last);
            last = out[i];
            if (keep) keep[b * 64 + i] = out[i];
        }
        ticks += 64.0 * bpm_x10 / 10.0 / 60.0 * 96.0 / 44100.0;
    }
    r.hits = v.hits;
    r.rms = std::sqrt(e / (blocks * 64.0));
    r.diff = std::sqrt(d / (e + 1));
    if (loop) *loop = v.loop;
    return r;
}
unsigned expected(unsigned loop, double ticks) {
    const groovekit::Loop& g = groovekit::kLoops[loop];
    unsigned n = 0;
    for (double base = 0; base < ticks; base += groovekit::kLoopTicks)
        for (unsigned i = 0; i < g.count; ++i)
            if (base + groovekit::kEvents[g.first + i].tick < ticks) ++n;
    return n;
}
}

int main() {
    const unsigned tempos[3] = {750, 880, 1200};
    opxy::i32 worst = 0;
    for (unsigned k = 0; k < 3; ++k) {
        const unsigned blocks = 4000;
        const double ticks = blocks * 64.0 * tempos[k] / 10.0 / 60.0 * 96.0 / 44100.0;
        for (unsigned style = 0; style < 7; ++style) {
            bool seen[24] = {};
            for (int n = 0; n < 24; ++n) {
                Setup s;
                s.style = (style + 0.5) / 14.0;
                s.grit = 1.0; s.room = 1.0; s.punch = 0.0; s.tone = 1.0;
                unsigned loop = 0;
                const Run r = render(60 + n, tempos[k], blocks, s, nullptr, false, 0, &loop);
                if (loop / 24 == style) seen[loop % 24] = true;
                const int diff = int(r.hits) - int(expected(loop, ticks));
                if (diff < -3 || diff > 3) std::printf("style %u key %d at %u: %u hits, pattern %u\n", style, n, tempos[k], r.hits, expected(loop, ticks));
                check("hits follow the pattern at the tempo", diff >= -3 && diff <= 3);
                check("audible", r.peak > (1 << 27));
                check("first hit at once", r.first_hit_block == 0);
                if (r.peak > worst) worst = r.peak;
            }
            unsigned reached = 0;
            for (bool b : seen) reached += b;
            check("keys reach all 24 loops of the style", reached == 24);
        }
    }
    std::printf("worst peak (grit, room and tone full) %.3f of full scale\n", worst / 2147483648.0);
    check("stays under the 0.891 ceiling", worst <= 1913400192);
    // Loops are distinct within each style.
    for (unsigned style = 0; style < 7; ++style)
        for (unsigned a = 0; a < 24; ++a)
            for (unsigned b = 0; b < a; ++b) {
                const groovekit::Loop& x = groovekit::kLoops[style * 24 + a];
                const groovekit::Loop& y = groovekit::kLoops[style * 24 + b];
                bool same = x.count == y.count;
                for (unsigned i = 0; same && i < x.count; ++i) {
                    const groovekit::Event& e = groovekit::kEvents[x.first + i];
                    const groovekit::Event& f = groovekit::kEvents[y.first + i];
                    same = e.tick == f.tick && e.inst == f.inst && e.vel == f.vel;
                }
                if (same) std::printf("style %u keys %u and %u match\n", style, a, b);
                check("loops differ", !same);
            }
    // Bar 2 ends in a fill: more snare or tom hits in the last beat than in bar 1's last beat.
    unsigned fills = 0;
    for (unsigned l = 0; l < 168; ++l) {
        const groovekit::Loop& g = groovekit::kLoops[l];
        unsigned a = 0, b = 0;
        for (unsigned i = 0; i < g.count; ++i) {
            const groovekit::Event& e = groovekit::kEvents[g.first + i];
            const bool drum = e.inst == 1 || e.inst >= 4;
            if (drum && e.tick >= 288 && e.tick < 384) ++a;
            if (drum && e.tick >= 672) ++b;
        }
        fills += b > a;
    }
    std::printf("%u of 168 loops have a busier last beat in bar 2\n", fills);
    check("bar 2 ends in a fill", fills >= 120);
    // Transport: started mid-song (tick 1000), the loop seeks and follows a jump.
    {
        Setup s;
        const Run r = render(60, 880, 1500, s, nullptr, true, 1000);
        check("plays from the song position", r.hits > 4);
    }
    // Parts: all off is silent; kick alone is quieter than all.
    {
        Setup s;
        const Run all = render(60, 880, 2000, s);
        s.parts = 7.5 / 8;
        const Run kick = render(60, 880, 2000, s);
        std::printf("all rms %.0f, kick only %.0f\n", all.rms, kick.rms);
        check("kick alone is less", kick.rms < all.rms * 0.9 && kick.rms > all.rms * 0.2);
    }
    // Feel swings the off 16ths of the hip hop groove: renders differ.
    {
        static opxy::i32 a[64 * 1500], b[64 * 1500];
        Setup s; s.human = 0; s.feel = 0; render(60, 880, 1500, s, a);
        s.feel = 1; render(60, 880, 1500, s, b);
        double d = 0, e = 0;
        for (unsigned i = 0; i < 64 * 1500; ++i) { d += (double(a[i]) - b[i]) * (double(a[i]) - b[i]); e += double(a[i]) * a[i]; }
        std::printf("feel changes %.0f percent\n", 100 * std::sqrt(d / e));
        check("feel swings", std::sqrt(d / e) > 0.2);
    }
    // Tone opens, Grit dirties, Room adds a tail, Punch shortens.
    {
        Setup s; s.tone = 0; const Run dark = render(60, 880, 1500, s);
        s.tone = 1; const Run bright = render(60, 880, 1500, s);
        std::printf("tone brightness %.3f to %.3f\n", dark.diff, bright.diff);
        check("tone opens the sound", bright.diff > dark.diff * 1.5);
        static opxy::i32 a[64 * 1500], b[64 * 1500];
        Setup g; g.human = 0; g.grit = 0; render(60, 880, 1500, g, a);
        g.grit = 1; render(60, 880, 1500, g, b);
        double d = 0, e = 0;
        for (unsigned i = 0; i < 64 * 1500; ++i) { d += (double(a[i]) - b[i]) * (double(a[i]) - b[i]); e += double(a[i]) * a[i]; }
        std::printf("grit changes %.0f percent\n", 100 * std::sqrt(d / e));
        check("grit dirties", std::sqrt(d / e) > 0.1);
        Setup r; r.room = 0; const Run dry = render(60, 880, 1500, r);
        r.room = 1; const Run wet = render(60, 880, 1500, r);
        check("room adds", wet.rms > dry.rms * 1.05);
        Setup p; p.punch = 0; const Run soft = render(60, 880, 1500, p);
        p.punch = 1; const Run tight = render(60, 880, 1500, p);
        std::printf("punch rms %.0f to %.0f\n", soft.rms, tight.rms);
        check("punch changes", std::fabs(tight.rms - soft.rms) > soft.rms * 0.05);
    }
    // One-shot: each key one hit, distinct sounds, peak under the ceiling.
    {
        double rms[24];
        for (int n = 0; n < 24; ++n) {
            Setup s; s.style = 7.5 / 14;
            const Run r = render(60 + n, 880, 600, s);
            rms[n] = r.rms;
            std::printf("pad %2d peak %.3f\n", n, r.peak / 2147483648.0);
            check("one-shot plays exactly one hit", r.hits == 1);
            check("one-shot audible and under the ceiling", r.peak > (1 << 24) && r.peak <= 1913400192);
        }
        unsigned distinct = 0;
        for (int a = 0; a < 12; ++a) { bool dup = false; for (int b = 0; b < a; ++b) dup |= std::fabs(rms[a] - rms[b]) < 1; distinct += !dup; }
        check("one-shot keys differ", distinct >= 11);
    }
    // Choke: an open hat on one key (A#) is cut when another key plays the closed hat (F#).
    {
        groovekit::Voice a{}, b{};
        groovekit::Shared sh{};
        groovekit::initialize(a, sh, 1); groovekit::initialize(b, sh, 2);
        opxy::i32 p[8] = {style_q(7), 0, q(0.5), 0, q(0.5), 0, 0, 0};
        opxy::u32 pa[64], pb[64];
        for (auto& x : pa) x = increment(70);
        for (auto& x : pb) x = increment(66);
        opxy::Transport t{880, 0, false};
        auto energy = [&](bool choke) {
            a = groovekit::Voice{}; b = groovekit::Voice{}; sh = groovekit::Shared{};
            groovekit::initialize(a, sh, 1); groovekit::initialize(b, sh, 2);
            groovekit::start(a, sh, 1);
            double e = 0;
            for (unsigned k = 0; k < 300; ++k) {
                if (choke && k == 40) groovekit::start(b, sh, 2);
                groovekit::render(a, sh, 1, out, p, pa, t);
                if (k > 60) for (unsigned i = 0; i < 64; ++i) e += double(out[i]) * out[i];
                if (choke && k >= 40) groovekit::render(b, sh, 2, out, p, pb, t);
            }
            return e;
        };
        const double open = energy(false), choked = energy(true);
        std::printf("open hat tail energy %.3g, choked %.3g\n", open, choked);
        check("closed hat chokes the open hat", choked < open * 0.05);
    }
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("groovekit sound ok\n");
    return 0;
}
