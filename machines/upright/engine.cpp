#include "core.h"
#include "tables.hpp"
#include "patterns.hpp"
#include "loud.hpp"

namespace { const opxy::i32 kLoud_upright = loud::gain_q31(3.1623); }  // +10 dB
#include <opxy/math/Q31.hpp>

// Upright Bass (kit 013): a woody plucked double bass. The string is a
// Karplus-Strong delay loop (a 2048-word line, so down to about 22 Hz) with a
// lowpass in the loop for the wood, excited by a finger: a soft noise burst
// coloured by Pluck plus a half-sine thump, with a short finger click on top.
// Mode (kit 014): play, major or minor; Key is C..B, so the screen header
// shows e.g. "minor" and "Am". Play mode: chromatic, following the keys; a new pitch while a note is held
// glides there (legato slide), and Slide adds a grace note that slides in
// from below on each new note. Pattern mode: pick the Key (C..B major or
// Cm..Bm minor) and each keyboard key plays its own bass line in that key,
// locked to the tempo, with slides, dead notes and ghost notes. The octave you
// play in moves the line by an octave. Page 1 is Tone, Pluck, Slide, Level;
// page 2 is Mode, Key, Feel, Decay. Original code, no samples.
// MIT, copyright 2026 Open-XY contributors. The SDK headers this file includes
// are Open-XY, MIT, copyright the Open-XY contributors (etcetc000).
namespace upright {
namespace {
using opxy::i32;
using opxy::u32;
using opxy::q31::multiply;

const i32 kFull = 2147483647;
const u32 kA1 = 5356535u;  // 55 Hz as a Q32 phase increment
const i32 kMaxPeriod = 2040 << 8;
const i32 kMinPeriod = 24 << 8;
const signed char kMajor[7] = {0, 2, 4, 5, 7, 9, 11};
const signed char kMinor[7] = {0, 2, 3, 5, 7, 8, 10};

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
i32 dice(u32& s) { return i32(xorshift(s) >> 17) - 16384; }  // -16384..16383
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
// Note name and octave from a pitch increment (no logarithm), as in Shaker.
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
    octave = o - 5;
}
// Q16 ticks per 64-sample block.
u32 block_advance(u32 bpm_x10) { return bpm_x10 * 15u + (bpm_x10 * 59929u) / 275625u; }
i32 decay_of(i32 index) { return kDecay[index < 0 ? 0 : index > 127 ? 127 : index]; }
// Period in Q8 samples of a Q32 phase increment (one 32-bit division).
i32 period_of(u32 increment) {
    if (increment < 65536u) return kMaxPeriod;
    const u32 p = 0xFFFFFFFFu / (increment >> 8);
    return p > u32(kMaxPeriod) ? kMaxPeriod : p < u32(kMinPeriod) ? kMinPeriod : i32(p);
}
// Period of a pitch in semitones above A1.
i32 period_of_semis(i32 semis) {
    const u32 r = cents_ratio(semis * 100);
    return period_of((kA1 >> 8) * r >> 8);
}
// Swing and feel for 75 to 120 BPM, Q10, as in the drum kits.
u32 tempo_feel(u32 bpm_x10) {
    if (bpm_x10 <= 750u) return 1100u;
    if (bpm_x10 <= 850u) return 1100u - (bpm_x10 - 750u) * 76u / 100u;
    if (bpm_x10 <= 900u) return 1024u;
    if (bpm_x10 <= 1200u) return 1024u - (bpm_x10 - 900u) * 164u / 300u;
    if (bpm_x10 <= 1600u) return 860u - (bpm_x10 - 1200u) * 160u / 400u;
    return 700u;
}
// A note's time in Q16 ticks from its cycle's start: swing on the line's grid
// and a little human drift (bass sits a touch behind), scaled by Feel.
i32 note_time(const Voice& v, const Line& l, const Note& n, u32 feel10, u32& seed) {
    i32 t = i32(n.tick) << 16;
    if (l.grid && (n.tick / l.grid) & 1u && n.tick % l.grid == 0) {
        u32 base = u32(l.swing) * 4u;
        u32 amount = feel10 < 512u ? base * feel10 >> 9 : base + ((1200u - base) * (feel10 - 512u) >> 9);
        amount = amount * tempo_feel(v.bpm_x10) >> 10;
        if (amount > 1200u) amount = 1200u;
        t += i32(((u32(l.grid) << 16) / 3u >> 10) * amount);
    }
    const i32 fs = feel10 < 512u ? 256 + i32(feel10 * 3u >> 1) : 1024 + i32((feel10 - 512u) * 2u);
    i32 ms_q4 = (16 * 4 + (dice(seed) * 48 >> 14)) * fs >> 10;  // 4 ms late, plus or minus 3
    t += (ms_q4 * 2822 >> 10) * i32(v.advance >> 6) >> 6;
    return t;
}
u32 seek(const Line& l, i32 position, i32 grace) {
    u32 i = 0;
    while (i < l.count && (i32(kNotes[l.first + i].tick) << 16) < position - grace) ++i;
    return i;
}
// Semitones above A1 of a scale degree in the Key.
i32 semis_of(opxy::Parameters p, const Note& n, i32 octave) {
    const u32 name = enum_step(p, 5, 12);                        // Key: C..B
    const signed char* scale = enum_step(p, 4, 3) == 2u ? kMinor : kMajor;  // Mode: play, major, minor
    i32 d = n.degree, o = 0;
    while (d < 0) { d += 7; --o; }
    while (d >= 7) { d -= 7; ++o; }
    // Root from E1 up to D#2 (the open low string up a fourth), so lines sit low.
    const i32 root = i32((name + 12u - 4u) % 12u) - 5;  // E1 is 5 below A1
    return root + 12 * (o + octave) + scale[d] + n.accidental;
}

// Pluck the string: a burst of coloured noise and a thump, one period long.
void pluck(Voice& v, opxy::Parameters p, i32 velocity_q15, bool dead, bool soft) {
    const u32 pluck10 = slot10(p, 1);
    v.exc_left = v.period >> 8;
    v.exc_amp = velocity_q15 << 15;
    if (soft) v.exc_amp >>= 2;
    if (dead) v.exc_amp >>= 1;
    v.exc_color = i32(kSvf[80u + pluck10 * 5u / 8u]) >> 1;  // darker thumb to snappy finger
    v.thump_phase = 0;
    v.thump_inc = 0x80000000u / u32(v.exc_left ? v.exc_left : 1);
    v.finger = soft ? 0 : (v.exc_amp >> 10) * i32(256 + pluck10) >> 3;
    v.finger_decay = decay_of(30);
    v.mute = dead ? decay_of(40) : 0;
    ++v.plucks;
}
// Start a pitch: slide from below when asked (a grace note), else jump.
void set_pitch(Voice& v, i32 period, bool slide, u32 slide10, bool glide) {
    v.target = period;
    if (glide) return;  // legato: the glide coefficient carries it there
    if (slide && slide10) {
        // From up to two semitones below (period longer), arriving in 30 to 90 ms.
        const i32 below = period + multiply(period, i32(kFull / 1024 * i32(slide10 >> 2) / 2));
        v.period = below > kMaxPeriod ? kMaxPeriod : below;
    } else {
        v.period = period;
    }
}
// Per block: glide, loop filter and gain from Tone and Decay, mute.
void block_update(Voice& v, opxy::Parameters p, bool fast) {
    const u32 tone10 = slot10(p, 0), slide10 = slot10(p, 2), decay10 = slot10(p, 7);
    // Glide: per block a share of the way; Slide 0 lands in a block or two,
    // full has a 60 ms time constant (there in about 180 ms).
    const i32 share = fast ? 1 << 29 : i32(kFull / 2 / (1 + i32(slide10 * slide10 / 26214u)));
    v.period += multiply(v.target - v.period, share);
    // Loop lowpass: dark wood to bright gut.
    v.damp = kSvf[60u + tone10 * 7u / 10u] >> 1;
    // Loop gain: -60 dB in about 0.13 s (Decay 0) to 4 s (full), as a
    // per-sample decay raised to the period (square and multiply).
    const i32 decay = decay_of(70 + i32(decay10 * 50u >> 10));
    i32 g = kFull;
    for (i32 n = v.period >> 8, sq = decay; n; n >>= 1, sq = multiply(sq, sq))
        if (n & 1) g = multiply(g, sq);
    v.feedback = v.mute ? multiply(g, v.mute) : g;
    // The loop lowpass delays by about (1 - c) / c samples: take it off the line.
    const i32 c16 = v.damp >> 15;
    v.lag = c16 > 0 ? (((65536 - c16) << 8) / c16) : 0;
    const i32 target = p[3] < 0 ? 0 : p[3];
    v.level += (target - v.level) >> 2;
}

// Output stage, before the x12 makeup: knee at 3/8 and ceiling at 1/2 of half scale.
const u32 kKnee = 33554432u, kCeiling = 44739242u;
// The string over [from, to) samples.
void play(Voice& v, opxy::Output out, u32 from, u32 to) {
    const i32 period = v.period, fb = v.feedback, damp = v.damp, color = v.exc_color, level = v.level;
    i32 delay = period - v.lag;
    if (delay < (4 << 8)) delay = 4 << 8;
    const u32 whole = u32(delay >> 8), frac = u32(delay & 255);
    u32 w = v.write, noise = v.noise;
    i32 low = v.loop_low, el = v.exc_low, dcx = v.dc_x, dcy = v.dc_y, body = v.body_low, fl = v.finger_low;
    for (u32 i = from; i < to; ++i) {
        // Read one period back, linear between samples.
        const i32 a = v.string[(w - whole) & 2047u], b = v.string[(w - whole - 1u) & 2047u];
        i32 x = a + ((b - a) >> 8) * i32(frac);
        low += multiply(x - low, damp);
        i32 in = multiply(low, fb);
        if (v.exc_left > 0) {
            const i32 n = i32(xorshift(noise)) >> 2;
            el += multiply(n - el, color);
            const u32 ph = v.thump_phase;
            const i32 t = i32(ph >> 17);  // half-sine: x (1 - x) over the burst
            const i32 thump = (t * (16384 - t)) << 2;
            in += multiply(el, v.exc_amp) + multiply(thump, v.exc_amp);
            v.thump_phase = ph + v.thump_inc;
            --v.exc_left;
        }
        v.string[w & 2047u] = in;
        ++w;
        // DC block, a little body warmth, the finger click.
        dcy = in - dcx + dcy - (dcy >> 10);
        dcx = in;
        body += (dcy - body) >> 2;
        i32 y = body;
        if (v.finger) {
            const i32 n = i32(xorshift(noise)) >> 3;
            fl += (n - fl) >> 1;
            y += multiply(n - fl, v.finger);
            v.finger = multiply(v.finger, v.finger_decay);
            if (v.finger < 4096) v.finger = 0;
        }
        // Kit 014 loudness: makeup x12 (was x3) puts the held note's RMS with
        // Piano and Choir (about -25 dBFS); a soft knee above 3/8 of half
        // scale (slope 1/4) and a ceiling at half of half scale hold the
        // pluck transient, so a full-velocity chord of four voices stays
        // under full scale.
        i32 z = multiply(y, level);
        const i32 sg = z >> 31;
        u32 m = u32((z ^ sg) - sg);
        if (m > kKnee) m = kKnee + ((m - kKnee) >> 2);
        if (m > kCeiling) m = kCeiling;
        y = i32((m * 3u) << 2);
        // Kit 019: 10 dB of make-up after the knee, into the soft ceiling.
        out[i] = loud::out((y ^ sg) - sg, kLoud_upright);
    }
    v.write = w; v.noise = noise; v.loop_low = low; v.exc_low = el; v.dc_x = dcx; v.dc_y = dcy; v.body_low = body;
    v.finger_low = fl;
}
void reset_string(Voice& v) {
    for (u32 i = 0; i < 2048u; ++i) v.string[i] = 0;
    v.loop_low = v.exc_low = v.dc_x = v.dc_y = v.body_low = v.finger_low = 0;
    v.exc_left = 0;
}
// Pattern note: the next line note sounds (or a dead note thumps).
void pattern_note(Voice& v, opxy::Parameters p, const Note& n) {
    const bool dead = n.flags & 2u;
    const i32 semis = dead ? v.last_semis : semis_of(p, n, v.octave);
    v.last_semis = semis;
    const bool glide = (n.flags & 4u) && v.plucks;
    set_pitch(v, period_of_semis(semis), n.flags & 1u, slot10(p, 2) | 256u, glide);
    pluck(v, p, i32(n.vel) * 128, dead, glide);
}
}

inline void initialize(Voice& voice, Shared&, opxy::u32 owner) {
    voice.noise = 0x9e3779b9u ^ (owner * 2654435761u);
    if (!voice.noise) voice.noise = 1;
    voice.started = 0;
    voice.level = 0;
    voice.period = voice.target = 200 << 8;
    voice.write = 0;
    reset_string(voice);
}

inline void start(Voice& voice, Shared&, opxy::u32) {
    voice.started = 0;
    voice.plucks = 0;
}

inline void destroy(Voice&, Shared&, opxy::u32) {}

__attribute__((always_inline)) inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output, opxy::Parameters parameters,
                   opxy::Pitch pitch, const opxy::Transport& transport) {
    u32 bpm = transport.bpm_x10;
    if (bpm < 200u || bpm > 3000u) bpm = 1200u;
    if (bpm != voice.bpm_x10) { voice.bpm_x10 = bpm; voice.advance = block_advance(bpm); }
    const bool pattern = enum_step(parameters, 4, 3) != 0u;  // major or minor plays the lines
    const u32 feel10 = slot10(parameters, 6);
    if (!pattern) {
        // Play mode: chromatic. A fresh note plucks (with a grace slide); a
        // new pitch while held glides there.
        const u32 inc = pitch[0];
        if (!voice.started) {
            voice.started = 1;
            voice.last_input = inc;
            voice.mute = 0;
            set_pitch(voice, period_of(inc), true, slot10(parameters, 2), false);
            pluck(voice, parameters, 32767, false, false);
        } else if (inc != voice.last_input) {
            const u32 d = inc > voice.last_input ? inc - voice.last_input : voice.last_input - inc;
            voice.last_input = inc;
            // Bends and vibrato follow at once; a jump of a semitone or more slides.
            if (d > (inc >> 5)) set_pitch(voice, period_of(inc), false, 0, true);
            else voice.target = voice.period = period_of(inc);
        }
        block_update(voice, parameters, false);
        play(voice, output, 0, 64);
        return;
    }
    if (!voice.started) {
        note_of(pitch[0], voice.line, voice.octave);
        if (voice.octave > 2) voice.octave = 2;
        if (voice.octave < 0) voice.octave = 0;
        voice.started = 1;
        voice.off_time = -1;
        voice.clock_ticks = transport.playing ? transport.ticks96 : 0u;
        voice.clock_frac = 0;
        const Line& l = kLines[voice.line];
        voice.cycle_base = voice.clock_ticks - voice.clock_ticks % l.length;
        const i32 into = i32(voice.clock_ticks - voice.cycle_base) << 16;
        voice.event = seek(l, into, 6 << 16);
        voice.next_cycle = 0;
        if (voice.event >= l.count) { voice.event = 0; voice.next_cycle = i32(l.length) << 16; }
        voice.next_time = voice.next_cycle + note_time(voice, l, kNotes[l.first + voice.event], feel10, voice.noise);
        if (voice.next_time < into) voice.next_time = into;
    } else if (transport.playing) {
        const i32 drift = i32(transport.ticks96 - voice.clock_ticks);
        if (drift > 1 || drift < -1) {
            const Line& l = kLines[voice.line];
            voice.clock_ticks = transport.ticks96;
            voice.clock_frac = 0;
            voice.cycle_base = voice.clock_ticks - voice.clock_ticks % l.length;
            const i32 into = i32(voice.clock_ticks - voice.cycle_base) << 16;
            voice.event = seek(l, into, 0);
            voice.next_cycle = 0;
            voice.off_time = -1;
            if (voice.event >= l.count) { voice.event = 0; voice.next_cycle = i32(l.length) << 16; }
            voice.next_time = voice.next_cycle + note_time(voice, l, kNotes[l.first + voice.event], feel10, voice.noise);
        }
    }
    const Line& l = kLines[voice.line];
    i32 position = (i32(voice.clock_ticks - voice.cycle_base) << 16) + i32(voice.clock_frac);
    const i32 end = position + i32(voice.advance);
    // A note ending this block mutes the string (the finger comes down).
    if (voice.off_time >= 0 && voice.off_time < end) { voice.mute = decay_of(52); voice.off_time = -1; }
    block_update(voice, parameters, false);
    u32 done = 0;
    for (unsigned guard = 0; guard < 8; ++guard) {
        if (voice.next_time >= end) break;
        u32 at = 0;
        if (voice.next_time > position) at = (u32(voice.next_time - position) * 64u) / voice.advance;
        if (at > 63u) at = 63u;
        if (at < done) at = done;
        play(voice, output, done, at);
        done = at;
        const Note& n = kNotes[l.first + voice.event];
        pattern_note(voice, parameters, n);
        voice.off_time = voice.next_time + (i32(n.length) << 16) - (6 << 16);
        block_update(voice, parameters, !(n.flags & 5u));
        ++voice.event;
        if (voice.event >= l.count) { voice.event = 0; voice.next_cycle += i32(l.length) << 16; }
        voice.next_time = voice.next_cycle + note_time(voice, l, kNotes[l.first + voice.event], feel10, voice.noise);
    }
    play(voice, output, done, 64);
    u32 frac = voice.clock_frac + voice.advance;
    voice.clock_ticks += frac >> 16;
    voice.clock_frac = frac & 65535u;
    const u32 length = l.length;
    while (voice.clock_ticks - voice.cycle_base >= length) {
        voice.cycle_base += length;
        voice.next_time -= i32(length) << 16;
        voice.next_cycle -= i32(length) << 16;
        if (voice.off_time >= 0) voice.off_time -= i32(length) << 16;
    }
}
}
