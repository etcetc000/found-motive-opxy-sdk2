#include "core.h"
#include "tables.hpp"
#include <opxy/math/Q31.hpp>

// Choir (kit 011): a small a cappella choir. Every held note gets a singer
// whose register and timbre follow its pitch, bass to soprano, and Fill adds
// more singers who double the note in other octaves and at the fifth, up to a
// full choir of eight. Each singer is a glottal pulse with jitter and shimmer,
// breath noise, a parallel bank of four formant resonators morphing between
// a, e, i, o and u, and a soft onset consonant (m, n, l, d or t). Each onset
// picks its own vowel and consonant near the knobs, so the same chord twice
// never sings quite the same. A small wooden body and room finish it.
// Inspired by teenage engineering's choir, the singing beech-wood dolls; this
// is original DSP with no teenage engineering code or samples.
// MIT, copyright 2026 Open-XY contributors. The SDK headers this file includes
// are Open-XY, MIT, copyright the Open-XY contributors (etcetc000).
namespace fmchoir {
namespace {
using opxy::i32;
using opxy::u32;
using opxy::q31::multiply;

// The eight singers: formant table, formant scale (Q12, a longer tract is
// lower), comfortable range (MIDI), breathiness (Q15), vibrato rate (0.01 Hz),
// source lowpass (Q15, lower is darker) and upper-formant level (Q10, the low
// voices keep F2..F4 under a strong F1 for a warm, full body).
struct Type { u32 table; i32 scale; u32 low, high; i32 breath; u32 rate; i32 tilt; u32 upper; };
const Type kTypes[8] = {
    {0, 3900, 40, 60, 2000, 500, 11500, 680},   // bass
    {0, 4096, 43, 63, 2100, 520, 12500, 720},   // baritone: rich and warm
    {1, 4096, 46, 67, 2500, 545, 15000, 940},   // tenor
    {2, 3950, 52, 72, 2800, 530, 15000, 940},   // contralto
    {2, 4096, 54, 74, 3000, 555, 15500, 980},   // alto
    {3, 3950, 57, 77, 3200, 570, 15500, 980},   // mezzo
    {3, 4050, 59, 79, 3300, 585, 16000, 1000},  // mezzo, brighter
    {3, 4096, 61, 81, 3400, 600, 16000, 1000},  // soprano
};
// Fill doubles, in cents from the played note, in the order they join.
const i32 kFill[7] = {-1200, 1200, 700, -500, 1900, -2400, 2400};
// Per-singer gain so a full choir sums like one loud voice (about 1/sqrt(n)), Q15.
const i32 kBlend[9] = {0, 32767, 23170, 18918, 16384, 14654, 13377, 12385, 11585};
// Consonant shapes: F1..F3 (Hz), opening level while closed (Q15), length (ms).
struct Shape { u32 f1, f2, f3; i32 open; i32 ms; i32 burst_ms; };
const Shape kShapes[6] = {
    {0, 0, 0, 32767, 0, 0},
    {250, 1000, 2200, 11000, 70, 0},  // m: a closed hum
    {250, 1500, 2500, 10000, 55, 0},  // n
    {360, 1100, 2700, 20000, 50, 0},  // l: a quick glide
    {260, 1700, 2600, 2500, 22, 4},   // d: closure then a soft burst
    {300, 1800, 3000, 0, 18, 11},     // t: silence then breath
};

// Mouth opening per sample during each consonant, Q10 of Q15 (compile-time divides).
const u32 kOpenStep[6] = {0, (32767u - 11000u) * 1024u / (70u * 44u), (32767u - 10000u) * 1024u / (55u * 44u),
                          (32767u - 20000u) * 1024u / (50u * 44u), (32767u - 2500u) * 1024u / (22u * 44u),
                          32767u * 1024u / (18u * 44u)};
// Wooden body: r = 0.99 at 320 Hz (r cos w / 2 and r^2, Q31). Kit 012: lower and
// broader (about 140 Hz wide, kit 011 was 420 Hz and 28 Hz wide) for warmth
// without a ringing, boxy peak.
const i32 kBodyA1 = 1061899787, kBodyA2 = 2104748723;
// Output lowpass, about 8 kHz (one pole, Q15): a gentle top so breath and the
// highest partials never pile up.
const i32 kAir = 22500;
// Per-singer make-up, Q15: kit 012 formants ring less, so the same loudness as kit 011.
const i32 kTrim = 14000;
u32 xorshift(u32& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
u32 slot10(opxy::Parameters p, u32 i) { return p[i] < 0 ? 0u : u32(p[i]) >> 21; }  // 0..1023
// Random in -1024..1023.
i32 signed10(u32& s) { return i32(xorshift(s) >> 21) - 1024; }
// 2^(cents/1200) in Q16, for -4800..4800 cents.
u32 cents_ratio(i32 cents) {
    if (cents < -4800) cents = -4800;
    if (cents > 4800) cents = 4800;
    i32 octave = 0;
    while (cents < 0) { cents += 1200; --octave; }
    while (cents >= 1200) { cents -= 1200; ++octave; }
    const u32 r = (kSemitone[cents / 100] * (kCent[cents % 100] >> 4)) >> 12;
    return octave >= 0 ? r << octave : r >> -octave;
}
// increment * ratio (Q16) in 32 bits.
u32 scale16(u32 inc, u32 ratio) { return (inc >> 16) * ratio + (((inc & 65535u) * (ratio >> 4)) >> 12); }
// MIDI note from a pitch increment (no logarithm).
u32 midi_of(u32 increment) {
    static const u32 edges[13] = {773586, 819586, 868321, 919954, 974658, 1032614, 1094016,
                                  1159070, 1227992, 1301012, 1378374, 1460336, 1547172};
    if (!increment) return 0;
    i32 o = 0;
    while (increment >= edges[12] && o < 11) { increment >>= 1; ++o; }
    while (increment < edges[0] && increment) { increment <<= 1; --o; }
    u32 n = 0;
    while (n < 11 && increment >= edges[n + 1]) ++n;
    const i32 m = o * 12 + i32(n);  // C4 is octave 5 above C-1
    return m < 0 ? 0u : m > 127 ? 127u : u32(m);
}
i32 cosine(u32 index) { return kCos[index > 1024u ? 1024u : index]; }  // cos(pi i / 1024), Q30

// The singer for a note: the one whose range centres nearest it, passing over
// any taken in the last few onsets so a chord spreads across the choir.
u32 choose(Shared& s, u32 midi) {
    u32 best = 8, near = 8, best_d = 0, near_d = 0;
    for (u32 t = 0; t < 8; ++t) {
        const i32 c = i32(kTypes[t].low + kTypes[t].high);  // twice the centre
        i32 d = i32(midi) * 2 - c; if (d < 0) d = -d;
        if (near == 8 || u32(d) < near_d) { near = t; near_d = u32(d); }
        if (s.used[t] && s.stamp - s.used[t] < 3u) continue;
        if (midi + 2 < kTypes[t].low || midi > kTypes[t].high + 2) continue;
        if (best == 8 || u32(d) < best_d) { best = t; best_d = u32(d); }
    }
    if (best == 8) best = near;
    s.used[best] = ++s.stamp;
    return best;
}

// A fresh onset: vowel and consonant picked near the knobs, never the same pair
// the singer type sang last, plus its own detune, delay and vibrato.
void onset(Singer& g, Shared& sh, Voice& v, opxy::Parameters p, u32 type, i32 interval, bool fill) {
    const u32 vary10 = slot10(p, 5), human10 = slot10(p, 6), cons10 = slot10(p, 1);
    u32& seed = sh.seed;
    seed ^= v.noise; xorshift(seed); v.noise ^= seed >> 3;
    g.on = 1; g.type = opxy::u8(type); g.interval = interval;
    g.tuned_midi = 255;
    i32 vowel = i32(slot10(p, 2)) * 4;                      // 0..4092: a e i o u
    u32 consonant = 0;
    for (u32 tries = 0; tries < 4; ++tries) {
        vowel = i32(slot10(p, 2)) * 4 + ((signed10(seed) * i32(vary10)) >> 9);  // up to +-2 vowels
        if (vowel < 0) vowel = -vowel;
        if (vowel > 4095) vowel = 8190 - vowel;
        consonant = 0;
        if (cons10 > 40u) {
            i32 c = 1 + ((i32(cons10) - 40) * 5 >> 10) + ((signed10(seed) * i32(vary10)) >> 18);  // +-2 types
            consonant = u32(c < 1 ? 1 : c > 5 ? 5 : c);
        }
        const u32 pick = (u32(vowel) >> 8) * 8u + consonant;  // 16 vowel steps
        if (pick != sh.last_pick[type] || vary10 < 8u) { sh.last_pick[type] = pick; break; }
    }
    g.vowel = vowel; g.consonant = opxy::u8(consonant);
    g.detune = (signed10(seed) * i32(human10) * 3) >> 20; // up to +-3 cents at full humanize (kit 011: 32)
    if (fill) g.detune += (signed10(seed) * 3) >> 10;      // doubles sit a little apart, +-3 cents
    i32 delay = i32(u32(signed10(seed) + 1024) * human10 >> 9);   // up to about 46 ms
    if (fill) delay += 300 + i32(u32(signed10(seed) + 1024) >> 1);
    g.delay = delay; g.age = 0; g.gain = 0; g.burst = 0;
    g.vib_phase = xorshift(seed);
    const i32 rate = i32(kTypes[type].rate) + ((signed10(seed) * i32(30 + human10 / 10)) >> 10);
    g.vib_step = u32(rate) * 6233u;                        // 2^32 * 64 / 44100 / 100 per 0.01 Hz
    g.drift = 0; g.shimmer = 32767; g.jitter = 65536; g.tilt = 0;
    for (u32 k = 0; k < 4; ++k) g.y1[k] = g.y2[k] = 0;
}

// Formant coefficients for this block: the vowel morph, scaled to the singer,
// blended toward the consonant shape while the mouth opens.
// Kit 012: formants follow the register. F1 rides just above f0 when the note
// climbs past it (as sopranos open the jaw), each formant keeps clear of the one
// below, bandwidths widen with f0 so no single harmonic rings, and the upper
// formants ease off high up so top notes sound open rather than strained.
void tune(Singer& g, i32 opening, u32 f0, u32 midi) {
    const Type& t = kTypes[g.type];
    const u32 high = midi > 64u ? (midi - 64u) * 40u : 0u;
    const u32 upper = (t.upper * (high < 640u ? 1024u - high : 384u)) >> 10;  // Q10
    u32 below = 0;
    const u32 at = u32(g.vowel), i = at >> 10, frac = at & 1023u;
    const Formant* a = kFormants[t.table][i];
    const Formant* b = kFormants[t.table][i < 4 ? i + 1 : 4];
    const Shape& s = kShapes[g.consonant];
    for (u32 k = 0; k < 4; ++k) {
        u32 hz = (a[k].hz * (1024u - frac) + b[k].hz * frac) >> 10;
        hz = (hz * u32(t.scale)) >> 12;
        if (g.consonant && k < 3 && opening < 32767) {
            const u32 c = k == 0 ? s.f1 : k == 1 ? s.f2 : s.f3;
            hz = (hz * u32(opening) + c * u32(32767 - opening)) >> 15;
        }
        i32 amp = i32((a[k].amp * (1024u - frac) + b[k].amp * frac) >> 10);
        if (k > 0) amp = i32((u32(amp) * upper) >> 10);
        u32 bw = (a[k].bw * (1024u - frac) + b[k].bw * frac) >> 10;
        bw += k < 2 ? f0 >> 2 : f0 >> 3;
        if (k == 0 && g.type < 2) bw += 25u;  // a broad, smooth F1 body, not a boxy peak
        if (k == 0 && hz < f0 + (f0 >> 3)) hz = f0 + (f0 >> 3);
        if (k > 0 && hz < below + 250u) hz = below + 250u;
        below = hz;
        if (hz > 9000u) hz = 9000u;
        const u32 index = (hz * 48697u) >> 20;           // w = pi * index / 1024
        const i32 one_minus_r = i32(bw * 152983u);       // pi * bw / 44100, Q31
        const i32 r = 2147483647 - one_minus_r;
        g.a1[k] = multiply(r, cosine(index));             // r cos w / 2, Q31 (cos is Q30)
        g.a2[k] = multiply(r, r);
        const i32 sine = cosine(512u - (index < 512u ? index : 511u));  // sin w, Q30
        g.g[k] = multiply(multiply(one_minus_r, sine) << 2, amp << 16);  // unity peak, times amplitude
    }
}

// One singer into the mix over a block.
void sing(Singer& g, u32 base, i32* mix, i32 blend, u32 vib10, u32 human10) {
    if (g.delay >= 64) { g.delay -= 64; return; }
    const u32 from = g.delay > 0 ? u32(g.delay) : 0u;
    g.delay = 0;
    const Type& t = kTypes[g.type];
    const Shape& s = kShapes[g.consonant];
    // The mouth opens out of the consonant (Q15), then a burst for d and t.
    i32 opening = 32767;
    const i32 length = s.ms * 44;
    if (g.consonant && g.age < length) {
        opening = s.open + i32((u32(g.age) * kOpenStep[g.consonant]) >> 10);
        if (opening > 32767) opening = 32767;
        if (g.age + 64 >= length) g.burst = s.burst_ms * 44;
    }
    const u32 f0 = ((g.increment >> 12) * 44100u) >> 20;  // last block's pitch, Hz
    const u32 midi = midi_of(g.increment ? g.increment : scale16(base, cents_ratio(g.interval)));
    // The singer, vowel and consonant stay fixed until the next onset.
    if (g.tuned_midi != midi || g.tuned_hz != f0 || g.tuned_opening != opening) {
        tune(g, opening, f0, midi);
        g.tuned_midi = opxy::u8(midi);
        g.tuned_hz = opxy::u16(f0);
        g.tuned_opening = opxy::u16(opening);
    }
    // A smoother, darker source high up, and less breath and noise.
    const u32 over = midi > 62u ? midi - 62u : 0u;
    i32 soft = t.tilt - i32(over * 420u); if (soft < 7000) soft = 7000;
    const u32 airy = over < 16u ? 1024u - over * 40u : 384u;  // Q10
    // Vibrato fades in over about 0.4 s, as singers let a held note bloom.
    g.vib_phase += g.vib_step;
    const u32 vp = g.vib_phase >> 21;  // 0..2047
    const i32 wave = cosine(vp < 1024u ? vp : 2048u - vp) >> 20;  // -1024..1024
    u32 fade = u32(g.age) >> 4; if (fade > 1024u) fade = 1024u;
    const i32 depth = i32((vib10 * 45u * fade) >> 10);             // cents Q10, up to 45 cents
    g.drift += i32(human10) * ((i32(g.phase ^ (g.phase >> 13)) & 255) - 128) >> 8;
    if (g.drift > 384) g.drift = 384;  // +-1.5 cents (kit 011: 8)
    if (g.drift < -384) g.drift = -384;
    const i32 cents = g.interval + g.detune + ((wave * depth) >> 20) + (g.drift >> 8);
    u32 inc = scale16(base, cents_ratio(cents));
    if (inc > 200000000u) inc = 200000000u;  // about 2 kHz
    g.increment = inc;
    // Fade in at onset, out when dropped.
    if (g.on == 2) { g.gain -= 3277; if (g.gain <= 0) { g.gain = 0; g.on = 0; return; } }
    else if (g.gain < 32767) { g.gain += 1800; if (g.gain > 32767) g.gain = 32767; }
    i32 level = (g.gain * blend) >> 15;            // Q15
    level = (level * opening) >> 15;
    level = (level * kTrim) >> 15;
    const i32 breath = i32((u32(t.breath) * airy) >> 10), a1a = g.a1[0], a1b = g.a1[1], a1c = g.a1[2], a1d = g.a1[3];
    const i32 a2a = g.a2[0], a2b = g.a2[1], a2c = g.a2[2], a2d = g.a2[3];
    const i32 ga = g.g[0], gb = g.g[1], gc = g.g[2], gd = g.g[3];
    i32 ya1 = g.y1[0], ya2 = g.y2[0], yb1 = g.y1[1], yb2 = g.y2[1], yc1 = g.y1[2], yc2 = g.y2[2], yd1 = g.y1[3], yd2 = g.y2[3];
    u32 phase = g.phase, noise = g.phase * 2654435761u + u32(g.age) + 1u;
    i32 tilt = g.tilt, shimmer = g.shimmer, burst = g.burst;
    u32 step = inc + u32(i32(inc >> 12) * i32(g.jitter));
    for (u32 i = from; i < 64; ++i) {
        const u32 last = phase;
        phase += step;
        if (phase < last) {  // a new glottal period: jitter and shimmer
            xorshift(noise);
            g.jitter = (i32(noise >> 27) - 16) * i32(human10) >> 12;           // up to +-0.1%
            shimmer = 32767 - i32(((noise >> 8) & 4095u) * (human10 + 200u) >> 9);  // up to about -11%
            step = inc + u32(i32(inc >> 12) * i32(g.jitter));
        }
        noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
        const i32 n = i32(noise) >> 17;  // Q15
        const u32 at = phase >> 24;
        i32 x = (kPulse[at] * shimmer) >> 15;
        x += (n * (at < 160u ? breath : breath >> 2)) >> 15;  // breath rides the open phase
        if (burst > 0) { x += n >> 2; --burst; }
        tilt += ((x - tilt) * soft) >> 15;  // soften the top, more so up high
        x = (tilt * level) >> 1;  // Q29
        const i32 ya = multiply(ga, x) + (multiply(a1a, ya1) << 2) - multiply(a2a, ya2); ya2 = ya1; ya1 = ya;
        const i32 yb = multiply(gb, x) + (multiply(a1b, yb1) << 2) - multiply(a2b, yb2); yb2 = yb1; yb1 = yb;
        const i32 yc = multiply(gc, x) + (multiply(a1c, yc1) << 2) - multiply(a2c, yc2); yc2 = yc1; yc1 = yc;
        const i32 yd = multiply(gd, x) + (multiply(a1d, yd1) << 2) - multiply(a2d, yd2); yd2 = yd1; yd1 = yd;
        mix[i] += ya + yb + yc + yd;  // alternate signs: no deep notches between formants
    }
    g.y1[0] = ya1; g.y2[0] = ya2; g.y1[1] = yb1; g.y2[1] = yb2; g.y1[2] = yc1; g.y2[2] = yc2; g.y1[3] = yd1; g.y2[3] = yd2;
    g.phase = phase; g.tilt = tilt; g.shimmer = shimmer; g.burst = burst;
    g.age += 64 - i32(from);
}

// This owner's census slot: its own, else a free or stale one.
u32 slot_of(Shared& s, u32 owner) {
    u32 pick = 16;
    for (u32 k = 0; k < 16; ++k) if (s.owner[k] == owner) return k;
    for (u32 k = 0; k < 16; ++k)
        if (!s.owner[k] || s.tick - s.seen[k] > 16u) { pick = k; break; }
    if (pick == 16) pick = owner & 15u;
    s.owner[pick] = owner; s.load[pick] = 1;
    return pick;
}
// Fresh voices, this voice's rank among them and the singers the others carry.
void census(Shared& s, u32 me, u32& active, u32& rank, u32& others) {
    active = 0; rank = 0; others = 0;
    for (u32 k = 0; k < 16; ++k) {
        if (!s.owner[k] || s.tick - s.seen[k] > 16u) continue;
        ++active;
        if (k == me) continue;
        if (s.owner[k] < s.owner[me]) ++rank;
        others += s.load[k];
    }
    if (!active) active = 1;
}
}

inline void initialize(Voice& voice, Shared& shared, opxy::u32 owner) {
    voice.noise = 0x9e3779b9u ^ (owner * 2654435761u);
    if (!voice.noise) voice.noise = 1;
    if (!shared.seed) shared.seed = 0x2545f491u;
    voice.started = 0;
    voice.level = 0;
    for (u32 k = 0; k < kSingers; ++k) voice.singer[k].on = 0;
}

inline void start(Voice& voice, Shared&, opxy::u32) { voice.started = 0; }

inline void destroy(Voice&, Shared& shared, opxy::u32 owner) {
    for (u32 k = 0; k < 16; ++k) if (shared.owner[k] == owner) shared.owner[k] = 0;
}

__attribute__((always_inline)) inline void render(Voice& voice, Shared& shared, opxy::u32 owner, opxy::Output output, opxy::Parameters parameters,
                   opxy::Pitch pitch) {
    if (!++shared.tick) shared.tick = 1;
    const u32 me = slot_of(shared, owner);
    shared.seen[me] = shared.tick;
    const u32 base = pitch[0];
    if (!voice.started) {
        voice.started = 1;
        voice.note = midi_of(base);
        voice.write = 0;
        voice.body1 = voice.body2 = 0;
        voice.air = 0;
        for (u32 k = 0; k < kRoom; ++k) voice.room[k] = 0;
        for (u32 k = 1; k < kSingers; ++k) voice.singer[k].on = 0;
        onset(voice.singer[0], shared, voice, parameters, choose(shared, voice.note), 0, false);
    }
    // Fill: the whole choir sings held notes plus fill singers, up to eight,
    // shared out between the held notes, the lowest owner first.
    u32 active, rank, others;
    census(shared, me, active, rank, others);
    const u32 fill10 = slot10(parameters, 4);
    u32 total = active + (((8u > active ? 8u - active : 0u) * fill10 + 512u) >> 10);
    if (total > 8u) total = 8u;
    const u32 extra = total - (active < total ? active : total);
    u32 mine = extra / active + (rank < extra % active ? 1u : 0u);  // per block, not per sample
    // A hard cap: never more than eight singers across the whole choir.
    u32 carried = 0;
    for (u32 k = 1; k < kSingers; ++k) if (voice.singer[k].on && k > mine) ++carried;  // still fading
    const u32 space_left = others + 1u + carried >= 8u ? 0u : 8u - others - 1u - carried;
    if (mine > space_left) mine = space_left;
    for (u32 k = 1; k < kSingers; ++k) {
        Singer& g = voice.singer[k];
        if (k <= mine) {
            if (g.on != 1) {
                // A double in another register: an octave, a fifth or a fourth away.
                i32 interval = kFill[k - 1];
                i32 m = i32(voice.note) + interval / 100;
                if (m > 81) { interval -= 2400; m -= 24; }
                if (m < 40) { interval += 2400; m += 24; }
                if (m > 81 || m < 36) interval = kFill[0];
                const i32 note = i32(voice.note) + interval / 100;
                onset(g, shared, voice, parameters, choose(shared, u32(note < 0 ? 0 : note)), interval, true);
            }
        } else if (g.on == 1) g.on = 2;
    }
    const i32 target = parameters[7] < 0 ? 0 : parameters[7];
    voice.level += (target - voice.level) >> 2;
    u32 sung = 0;
    for (u32 k = 0; k < kSingers; ++k) if (voice.singer[k].on) ++sung;
    shared.load[me] = sung;
    const i32 blend = kBlend[sung > 8u ? 8u : sung];
    const u32 vib10 = slot10(parameters, 0), human10 = slot10(parameters, 6), space10 = slot10(parameters, 3);
    i32 mix[64];
    for (u32 i = 0; i < 64; ++i) mix[i] = 0;
    for (u32 k = 0; k < kSingers; ++k)
        if (voice.singer[k].on) sing(voice.singer[k], base, mix, blend, vib10, human10);
    // Space: a warm wooden body (about 420 Hz) and a small, close room.
    const i32 body_gain = i32(space10 * 3072u);         // Q21 of the dry (broader body, same weight)
    const i32 room_gain = i32(space10 * 300u);         // Q20, up to about 0.3
    i32 b1 = voice.body1, b2 = voice.body2, air = voice.air;
    u32 w = voice.write;
    const i32 level = voice.level;
    for (u32 i = 0; i < 64; ++i) {
        const i32 dry = mix[i];
        const i32 b = (dry >> 11) + (multiply(kBodyA1, b1) << 2) - multiply(kBodyA2, b2);
        b2 = b1; b1 = b;
        i32 y = dry + (multiply(b, body_gain) << 10);
        const i32 early = voice.room[(w - 97u) & (kRoom - 1u)] + voice.room[(w - 211u) & (kRoom - 1u)];
        voice.room[w] = y - (early >> 2);
        w = (w + 1u) & (kRoom - 1u);
        y += multiply(early, room_gain) << 11;
        air += multiply(y - air, kAir << 16);
        y = multiply(air, level);
        if (y > 268435455) y = 268435455; else if (y < -268435455) y = -268435455;
        y <<= 2;  // make-up gain, after a clamp so it cannot wrap
        output[i] = y > 1073741823 ? 1073741823 : y < -1073741823 ? -1073741823 : y;
    }
    voice.body1 = b1; voice.body2 = b2; voice.air = air; voice.write = w;
}
}
