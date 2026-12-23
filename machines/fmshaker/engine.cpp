#include "core.h"
#include "tables.hpp"
#include "loud.hpp"

namespace { const opxy::i32 kLoud_fmshaker = loud::gain_q31(4.4668); }  // +13 dB
#include <opxy/math/Q31.hpp>

// Shaker (kit 009): a human-sounding shaker that plays tempo-locked patterns.
// Each key picks a pattern (by note name; the octave shifts brightness) that
// plays while the note is held, locked to the project tempo, so the note length
// sets the pattern length. The sound is original code after the idea of Perry
// Cook's PhISEM (Physically Informed Stochastic Event Modeling, 1997): a shake
// puts energy into a set of beads; collisions arrive at random, each a short
// burst of noise whose level follows the remaining energy, filtered by the
// shell's resonances. Forward strokes hit hard and bright; back strokes build
// slower, softer and darker. Every hit varies in timing, level and tone.
// MIT, copyright 2026 Open-XY contributors. The SDK headers this file includes
// are Open-XY, MIT, copyright the Open-XY contributors (etcetc000).
namespace fmshaker {
namespace {
using opxy::i32;
using opxy::u32;
using opxy::q31::multiply;

// One stroke of a pattern: its tick in the cycle (96 per quarter), accent
// (0..255) and direction (0 forward, 1 back).
struct Hit { unsigned char tick, accent, back; };
struct Pattern {
    unsigned char length;  // cycle length in ticks
    unsigned char grid;    // the swung subdivision in ticks, 0 for none
    unsigned char swing;   // built-in swing, of 255
    unsigned char count;
    Hit hits[16];
};
// By note name: C 8ths, C# 16ths, D swung 16ths, D# 8th triplets,
// E 16th triplets, F offbeat accent, F# push-pull, G quarters, G# ghost 16ths,
// A gallop, A# samba, B roll.
const Pattern kPatterns[12] = {
    {96, 48, 0, 2, {{0, 255, 0}, {48, 150, 1}}},
    {96, 24, 0, 4, {{0, 255, 0}, {24, 120, 1}, {48, 190, 0}, {72, 120, 1}}},
    {96, 24, 150, 4, {{0, 255, 0}, {24, 110, 1}, {48, 200, 0}, {72, 120, 1}}},
    {192, 0, 0, 6, {{0, 255, 0}, {32, 130, 1}, {64, 160, 0}, {96, 230, 1}, {128, 130, 0}, {160, 160, 1}}},
    {96, 0, 0, 6, {{0, 255, 0}, {16, 110, 1}, {32, 140, 0}, {48, 200, 1}, {64, 110, 0}, {80, 140, 1}}},
    {96, 24, 0, 4, {{0, 110, 0}, {24, 100, 1}, {48, 255, 0}, {72, 100, 1}}},
    {96, 24, 0, 4, {{0, 170, 0}, {24, 230, 1}, {48, 140, 0}, {72, 255, 1}}},
    {96, 0, 0, 2, {{0, 255, 0}, {48, 60, 1}}},
    {192, 24, 0, 8, {{0, 255, 0}, {24, 60, 1}, {48, 70, 0}, {72, 60, 1}, {96, 200, 0}, {120, 60, 1}, {144, 70, 0}, {168, 110, 1}}},
    {192, 24, 0, 6, {{0, 255, 0}, {48, 160, 1}, {72, 170, 0}, {96, 230, 1}, {144, 160, 0}, {168, 170, 1}}},
    {192, 24, 0, 8, {{0, 230, 0}, {24, 90, 1}, {48, 110, 0}, {72, 255, 1}, {96, 200, 0}, {120, 90, 1}, {144, 110, 0}, {168, 255, 1}}},
    {192, 12, 0, 16, {{0, 80, 0}, {12, 90, 1}, {24, 100, 0}, {36, 110, 1}, {48, 120, 0}, {60, 130, 1}, {72, 140, 0}, {84, 150, 1},
                      {96, 160, 0}, {108, 175, 1}, {120, 190, 0}, {132, 205, 1}, {144, 220, 0}, {156, 235, 1}, {168, 245, 0}, {180, 255, 1}}},
};

// Materials: resonance (Hz), pole radius and second resonance ratio and mix
// (Q15), bead count (collision chance of 65536), energy and sound decays
// (Q31 per sample), stroke build lengths, output trim (Q15), the top-end
// smoothing (two one-pole lowpass coefficients, Q31; full scale passes the
// second stage through) and the bead noise's two-tap
// shaping (this sample and the last, Q31).
// Kit 020: the pole radii are lower (the old egg, tube and seeds shells rang
// as narrow peaks between 6 and 11 kHz), the beads are denser and smaller
// (fewer, louder collisions were the grain), and each material has a gentle
// lowpass in place of the filter Kieran was adding by hand. The trims keep
// the kit 019 levels.
struct Material {
    u32 hz;
    i32 radius;
    u32 ratio_q8;
    i32 mix;
    u32 beads;
    i32 system_decay, sound_decay;
    u32 forward_build, back_build;
    i32 trim;
    i32 smooth, smooth2;
    i32 tap0, tap1;
    u32 boost;  // output shift after the smoothing; the trims sit that much lower, so the bead sum keeps its room
};
// Enum order keeps the stored preset words on their kit 019 material: the new
// soft egg takes the middle slot, between tube (12288) and cabasa (20480).
const u32 kMaterialCount = 5;
const Material kMaterials[kMaterialCount] = {
    // egg: small plastic shell, fine sand; bright and short.
    {5200, 1739461755, 512, 6554, 5200, 2146409000, 2061584302, 44, 260, 4600, 1889785610, 2147483647, 1610612736, 536870912, 2},
    // tube: long metal tube of seeds; double resonance, longer swish.
    {4300, 1889785610, 435, 9830, 9000, 2146839000, 2072321720, 70, 420, 1628, 1717986918, 2147483647, 1610612736, 536870912, 2},
    // soft: an egg of fine sand moved gently; dense tiny grains, a broad low
    // shell and a dark, warm top, swished in slowly (kit 020, after the soft
    // shaker on Bon Iver's "There's a Rhythmn").
    {3800, 1181116006, 512, 3277, 30000, 2146900000, 2083059138, 520, 1100, 1147, 751619277, 751619277, 2147483647, -1932735283, 3},
    // cabasa: steel beads on a wide shell; dense, crisp chick.
    {3100, 1503238553, 380, 6554, 18000, 2145336000, 1975684956, 30, 180, 2916, 1932735283, 2147483647, 1610612736, 536870912, 2},
    // seeds: a gourd with a few big seeds; sparse, woody.
    {2400, 1825361101, 640, 4915, 2400, 2146624000, 2072321720, 60, 330, 5432, 1610612736, 2147483647, 1610612736, 536870912, 2},
};

u32 slot10(opxy::Parameters p, u32 i) { return p[i] < 0 ? 0u : u32(p[i]) >> 21; }  // 0..1023
u32 enum_step(opxy::Parameters p, u32 i, u32 count) {
    const u32 v = p[i] < 0 ? 0u : u32(p[i]) >> 16;
    const u32 s = (v * count) >> 15;
    return s < count ? s : count - 1u;
}
u32 xorshift(u32& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}
// 2^(cents/1200) in Q16, for -4800..4800 cents.
u32 cents_ratio(i32 cents) {
    if (cents < -4800) cents = -4800;
    if (cents > 4800) cents = 4800;
    i32 octave = 0;
    while (cents < 0) { cents += 1200; --octave; }
    while (cents >= 1200) { cents -= 1200; ++octave; }
    const u32 r = (kSemitone[cents / 100] * (kCent[cents % 100] >> 4)) >> 12;  // fits 32 bits
    return octave >= 0 ? r << octave : r >> -octave;
}
// Note name and octave from a pitch increment (no logarithm).
void note_of(u32 increment, u32& name, i32& octave) {
    static const u32 edges[13] = {773586, 819586, 868321, 919954, 974658, 1032614, 1094016,
                                  1159070, 1227992, 1301012, 1378374, 1460336, 1547172};
    if (!increment) { name = 0; octave = 0; return; }
    i32 o = 0;
    while (increment >= edges[12] && o < 11) { increment >>= 1; ++o; }
    while (increment < edges[0] && increment) { increment <<= 1; --o; }
    u32 n = 0;
    while (n < 11 && increment >= edges[n + 1]) ++n;
    name = n;
    octave = o - 5;  // C4 (MIDI 60) is octave 5 from C-1
}
// Q16 ticks per 64-sample block: 64 * bpm_x10 / 275625 ticks, exactly split.
u32 block_advance(u32 bpm_x10) { return bpm_x10 * 15u + (bpm_x10 * 59929u) / 275625u; }

// A hit's time in Q16 ticks from its cycle's start, with swing and humanize.
i32 hit_time(const Pattern& p, u32 index, u32 swing10, u32 human10, u32& seed) {
    const Hit& h = p.hits[index];
    i32 t = i32(h.tick) << 16;
    if (p.grid && (h.tick / p.grid) & 1u) {
        u32 amount = swing10 + ((u32(p.swing) * (1024u - swing10)) >> 8);  // built-in swing leaves room for more
        if (amount > 1023u) amount = 1023u;
        t += i32(((u32(p.grid) << 16) / 3u >> 10) * amount);  // up to a triplet feel
    }
    // Up to 3 ticks early or late (about 15 ms at 120 BPM).
    const i32 r = i32(xorshift(seed) >> 17) - 16384;
    t += ((r * i32(human10)) >> 10) * 12;
    return t;
}
// The first hit at or after a position (Q16 ticks into the cycle), less grace.
u32 seek(const Pattern& p, i32 position, i32 grace) {
    u32 i = 0;
    while (i < p.count && (i32(p.hits[i].tick) << 16) < position - grace) ++i;
    return i;
}

void set_resonator(Voice& v, u32 k, u32 hz, i32 radius) {
    if (hz < 200u) hz = 200u;
    if (hz > 15000u) hz = 15000u;
    const u32 index = (hz * 2048u) / 44100u;  // w = pi * index / 1024
    v.a1[k] = multiply(radius, kCos[index > 1024u ? 1024u : index]) >> 1;  // r cos w / 2, Q31
    v.a2[k] = multiply(radius, radius);
}

// Start a stroke: energy build, collision gain and shell tuning, varied per hit.
void strike(Voice& v, const Hit& h, opxy::Parameters p) {
    const Material& m = kMaterials[enum_step(p, 4, kMaterialCount)];
    const u32 vary10 = slot10(p, 3), human10 = slot10(p, 2), stroke10 = slot10(p, 6), grain10 = slot10(p, 5);
    const i32 r1 = i32(xorshift(v.noise) >> 17) - 16384, r2 = i32(xorshift(v.noise) >> 17) - 16384;
    const i32 r3 = i32(xorshift(v.noise) >> 17) - 16384;
    // Level: accent, stroke contrast and up to 35% variation (plus a little humanize).
    i32 level = i32(h.accent) << 7;  // Q15
    if (h.back) level -= (level >> 10) * i32(stroke10 * 45u >> 7);  // back strokes up to 35% softer
    level += (level >> 10) * ((r1 * i32(vary10 * 11u + human10 * 3u) >> 10) >> 9);
    if (level < 0) level = 0;
    if (level > 40000) level = 40000;
    // Tone: material, Tone knob (+-1000 cents), octave (+-300 per), stroke, variation.
    i32 cents = i32(slot10(p, 0)) * 2000 / 1023 - 1000 + v.octave * 300;
    cents += h.back ? -i32(stroke10 * 450u >> 10) : i32(stroke10 * 250u >> 10);
    cents += (r2 * i32(vary10)) >> 14 << 3 >> 1;  // up to about +-250 cents
    const u32 hz = (m.hz * cents_ratio(cents)) >> 16;
    set_resonator(v, 0, hz, m.radius);
    set_resonator(v, 1, (hz * m.ratio_q8) >> 8, m.radius);
    v.mix2 = m.mix << 16;
    // Bead density: Grain knob, two octaves each way, varied a little per hit.
    i32 beads = i32((m.beads * cents_ratio(i32(grain10) * 4800 / 1023 - 2400)) >> 16);
    beads += (beads >> 10) * ((r3 * i32(vary10)) >> 14);
    v.threshold = beads < 16 ? 16u : beads > 40000 ? 40000u : u32(beads);
    // Build: forward strokes slam fast, back strokes swish in slower.
    u32 build = h.back ? m.back_build + ((m.back_build * stroke10) >> 10) : m.forward_build;
    build += (build * (u32(r1 + 16384) * vary10 >> 15)) >> 11;
    const i32 total = level << 15;  // Q30 of energy at full accent
    v.inject_left = i32(build);
    v.inject = total / i32(build);
    v.gain = (m.trim << 16) + (h.back ? 0 : (m.trim << 13));
    ++v.hits;
}

// The bead model over [from, to) samples.
void beads(Voice& v, opxy::Output out, u32 from, u32 to, const Material& m, i32 level) {
    i32 energy = v.energy, sound = v.sound, y1a = v.y1[0], y2a = v.y2[0], y1b = v.y1[1], y2b = v.y2[1];
    const i32 a1a = v.a1[0], a2a = v.a2[0], a1b = v.a1[1], a2b = v.a2[1], mix2 = v.mix2, gain = v.gain;
    const i32 sys = m.system_decay, snd = m.sound_decay, smooth = m.smooth, smooth2 = m.smooth2, tap0 = m.tap0, tap1 = m.tap1;
    const u32 boost = m.boost;
    u32 noise = v.noise, dice = v.dice;
    i32 xprev = v.xprev, lp = v.lp, lp2 = v.lp2;
    const u32 threshold = v.threshold;
    for (u32 i = from; i < to; ++i) {
        if (v.inject_left > 0) { energy += v.inject; --v.inject_left; }
        energy = multiply(energy, sys);
        dice = dice * 1664525u + 1013904223u;
        if ((dice >> 16) < threshold) {
            // Kit 020: dense beads can pile up, so the sum saturates instead of wrapping.
            const i32 add = multiply(energy, gain);
            sound = sound > 2147483647 - add ? 2147483647 : sound + add;
        }
        sound = multiply(sound, snd);
        noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
        // Kit 020: the bead noise is shaped by two taps. The kit 019 shells mix
        // in a quarter of the last sample, which halves the level at Nyquist,
        // so the grains have less fizz at the very top. The soft egg takes 0.9
        // of the last sample away instead, a gentle low cut below 2.5 kHz,
        // like a real egg shaker, which has little low end.
        const i32 x0 = multiply(i32(noise) >> 3, sound);
        const i32 x = multiply(x0, tap0) + multiply(xprev, tap1);
        xprev = x0;
        const i32 ya = x + (multiply(a1a, y1a) << 2) - multiply(a2a, y2a);
        y2a = y1a; y1a = ya;
        const i32 yb = x + (multiply(a1b, y1b) << 2) - multiply(a2b, y2b);
        y2b = y1b; y1b = yb;
        i32 y = ya + multiply(yb, mix2);
        // Kit 020: a gentle one-pole lowpass per material smooths the top.
        lp += multiply((y >> 1) - (lp >> 1), smooth) << 1;
        lp2 += multiply((lp >> 1) - (lp2 >> 1), smooth2) << 1;
        y = multiply(lp2, level);
        // The shift back up cannot wrap: anything past its room is held at the edge.
        const i32 room = 2147483647 >> boost;
        y = (y > room ? room : y < -room ? -room : y) << boost;
        // Kit 019: 13 dB of make-up into the soft ceiling (-1 dBFS); a shaker
        // is all transient, so the ceiling only rounds the hardest grains.
        out[i] = loud::out(y, kLoud_fmshaker);
    }
    v.energy = energy; v.sound = sound;
    v.y1[0] = y1a; v.y2[0] = y2a; v.y1[1] = y1b; v.y2[1] = y2b;
    v.xprev = xprev; v.lp = lp; v.lp2 = lp2;
    v.noise = noise; v.dice = dice;
}
}

inline void initialize(Voice& voice, Shared&, opxy::u32 owner) {
    voice.noise = 0x9e3779b9u ^ (owner * 2654435761u);
    if (!voice.noise) voice.noise = 1;
    voice.dice = owner * 69069u + 12345u;
    voice.energy = voice.sound = 0;
    for (unsigned k = 0; k < 2; ++k) voice.y1[k] = voice.y2[k] = voice.a1[k] = voice.a2[k] = 0;
    voice.level = 0;
    voice.xprev = voice.lp = voice.lp2 = 0;
    voice.started = 0;
}

inline void start(Voice& voice, Shared&, opxy::u32) {
    voice.started = 0;
    voice.hits = 0;
}

inline void destroy(Voice&, Shared&, opxy::u32) {}

inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output, opxy::Parameters parameters,
                   opxy::Pitch pitch, const opxy::Transport& transport) {
    u32 bpm = transport.bpm_x10;
    if (bpm < 200u || bpm > 3000u) bpm = 1200u;
    if (bpm != voice.bpm_x10) { voice.bpm_x10 = bpm; voice.advance = block_advance(bpm); }
    const u32 swing10 = slot10(parameters, 1), human10 = slot10(parameters, 2);
    if (!voice.started) {
        note_of(pitch[0], voice.pattern, voice.octave);
        voice.started = 1;
        // Locked to the song while it plays; from the note start when stopped.
        voice.clock_ticks = transport.playing ? transport.ticks96 : 0u;
        voice.clock_frac = 0;
        const Pattern& p = kPatterns[voice.pattern];
        voice.cycle_base = voice.clock_ticks - voice.clock_ticks % p.length;
        const i32 into = i32(voice.clock_ticks - voice.cycle_base) << 16;
        // A key pressed a little late still catches the hit it meant: 6 ticks of grace.
        voice.event = seek(p, into, 6 << 16);
        voice.next_cycle = 0;
        if (voice.event >= p.count) { voice.event = 0; voice.next_cycle = i32(p.length) << 16; }
        voice.next_time = voice.next_cycle + hit_time(p, voice.event, swing10, human10, voice.noise);
        if (voice.next_time < into) voice.next_time = into;
    } else if (transport.playing) {
        // Follow the song clock; jump when it moved (a locate or a loop).
        const i32 drift = i32(transport.ticks96 - voice.clock_ticks);
        if (drift > 1 || drift < -1) {
            const Pattern& p = kPatterns[voice.pattern];
            voice.clock_ticks = transport.ticks96;
            voice.clock_frac = 0;
            voice.cycle_base = voice.clock_ticks - voice.clock_ticks % p.length;
            const i32 into = i32(voice.clock_ticks - voice.cycle_base) << 16;
            voice.event = seek(p, into, 0);
            voice.next_cycle = 0;
            if (voice.event >= p.count) { voice.event = 0; voice.next_cycle = i32(p.length) << 16; }
            voice.next_time = voice.next_cycle + hit_time(p, voice.event, swing10, human10, voice.noise);
        }
    }
    const Pattern& p = kPatterns[voice.pattern];
    const Material& m = kMaterials[enum_step(parameters, 4, kMaterialCount)];
    // Level, smoothed per block.
    const i32 target = parameters[7] < 0 ? 0 : parameters[7];
    voice.level += (target - voice.level) >> 2;
    i32 position = (i32(voice.clock_ticks - voice.cycle_base) << 16) + i32(voice.clock_frac);
    const i32 end = position + i32(voice.advance);
    u32 done = 0;
    // Hits due in this block, each at its own sample.
    for (unsigned guard = 0; guard < 4; ++guard) {
        if (voice.next_time >= end) break;
        u32 at = 0;
        if (voice.next_time > position)
            at = (u32(voice.next_time - position) * 64u) / voice.advance;
        if (at > 63u) at = 63u;
        if (at < done) at = done;
        beads(voice, output, done, at, m, voice.level);
        done = at;
        strike(voice, p.hits[voice.event], parameters);
        // The next hit, in this cycle or the next one.
        ++voice.event;
        if (voice.event >= p.count) { voice.event = 0; voice.next_cycle += i32(p.length) << 16; }
        voice.next_time = voice.next_cycle + hit_time(p, voice.event, swing10, human10, voice.noise);
    }
    beads(voice, output, done, 64, m, voice.level);
    // Advance the clock; wrap the cycle.
    u32 frac = voice.clock_frac + voice.advance;
    voice.clock_ticks += frac >> 16;
    voice.clock_frac = frac & 65535u;
    const u32 length = p.length;
    while (voice.clock_ticks - voice.cycle_base >= length) {
        voice.cycle_base += length;
        voice.next_time -= i32(length) << 16;
        voice.next_cycle -= i32(length) << 16;
    }
}
}
