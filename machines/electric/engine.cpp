#include "core.h"
#include "tables.hpp"
#include "chords_pack.hpp"   // kit 028: chords.hpp and chords_reg.hpp as rows plus index
#include "patterns.hpp"
#include "loud.hpp"

// Kit 030 make-up (louder than Guitar): strums and riffs +10 dB, picking +11 dB,
// Notes +5 dB, the mono lead +9 dB.
namespace { const opxy::i32 kLoud_electric[4] = {loud::gain_q31(3.1623), loud::gain_q31(3.5481), loud::gain_q31(1.7783), loud::gain_q31(2.8184)}; }
#include <opxy/math/Q31.hpp>

// Electric (kit 030): a plucked electric guitar, every string a physical model
// (a Karplus-Strong loop with a fractional delay, a loop low-pass and a noise
// pick), heard through a pickup and an amp: Drive from clean to crunch into a
// cubic clip, a speaker cabinet, and a small Room. It strums the same chords
// and patterns as Guitar, adds ten riff patterns of open and palm-muted power
// chords (rock and alt rock, 4/4 and 3/4), and a mono lead mode with legato
// slides, bends that follow the pitch and a delayed vibrato. No samples.
// Original code and patterns. MIT, copyright 2026 Open-XY contributors. The SDK
// headers this file includes are Open-XY, MIT, copyright the Open-XY
// contributors (etcetc000).
namespace electric {
namespace {
using opxy::i32;
using opxy::u32;
using opxy::q31::multiply;

u32 slot10(opxy::Parameters p, u32 i) { return p[i] < 0 ? 0u : u32(p[i]) >> 21; }  // 0..1023
u32 enum_step(opxy::Parameters p, u32 i, u32 count) {
    const u32 v = p[i] < 0 ? 0u : u32(p[i]) >> 16;
    const u32 s = (v * count) >> 15;
    return s < count ? s : count - 1u;
}
u32 xorshift(u32& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
i32 dice(u32& s) { return i32(xorshift(s) >> 17) - 16384; }  // -16384..16383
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
u32 block_advance(u32 bpm_x10) { return bpm_x10 * 15u + (bpm_x10 * 59929u) / 275625u; }
// Samples to Q16 ticks at the current tempo.
i32 samples_to_ticks(const Voice& v, i32 samples) { return samples * i32(v.advance >> 6) >> 6 << 0; }

// The strum spread in samples for a stroke: Strum sets 4 to 60 ms, harder strokes are quicker.
i32 spread_of(u32 strum10, u32 vel, u32 kind) {
    i32 s = i32(176u + strum10 * 2470u / 1023u);  // 4 to 60 ms
    s = s * (1280 - i32(vel) * 2) >> 10;           // x1.25 soft to x0.75 hard
    if (kind == kUp) s = s * 3 >> 2;
    if (kind == kMute || kind == kMuteUp) s = s * 5 >> 3;
    return s;
}

const i32 kMaxPeriod = i32(kLine - 4u) << 8, kMinPeriod = 4 << 8;
// Loop gain per pass for a period (Q8 samples): the per-sample decay raised to
// the period, so every pitch dies away in the same time. Q16.
i32 feedback_of(i32 period, u32 midi, bool lead) {
    i32 idx = 116 - (i32(midi) - 40) / 3 + (lead ? 6 : 0);
    idx = idx < 60 ? 60 : idx > 127 ? 127 : idx;
    const i32 d = kDecay[idx];
    i32 g = 2147483647, b = d;
    u32 n = u32(period >> 8);
    while (n) { if (n & 1u) g = multiply(g, b); b = multiply(b, b); n >>= 1; }
    return g >> 15;
}
void tune(Slot& s, i32 period) {
    period = period < kMinPeriod ? kMinPeriod : period > kMaxPeriod ? kMaxPeriod : period;
    s.period = period;
}
// Start a string: MIDI note, gain Q15, after `delay` samples; the string's last note fades as it starts.
// `soft` 1 is a softer pick (rounder, a longer burst).
void pluck(Voice& v, u32 string, u32 midi, i32 gain, u32 delay, i32 damp, i32 bright, u32 soft) {
    i32 old = v.on_string[string];
    if (midi > 120u) midi = 120u;
    if (old >= 0 && v.slots[old].gain && !v.slots[old].fade) {
        v.slots[old].kill = delay;
        v.slots[old].fade = v.slots[old].gain / 900 + 1;  // about 20 ms
    }
    u32 best = 0, quiet = 0xffffffffu;
    for (u32 i = 0; i < kSlots; ++i) {
        const Slot& s = v.slots[i];
        if (!s.gain) { best = i; break; }
        bool owned = false;
        for (u32 k = 0; k < kStrings; ++k) owned |= v.on_string[k] == i32(i);
        const u32 q = u32(s.gain) + (owned ? 0x10000u : 0u);
        if (q < quiet) { quiet = q; best = i; }
    }
    for (u32 k = 0; k < kStrings; ++k)
        if (v.on_string[k] == i32(best)) v.on_string[k] = -1;
    Slot& s = v.slots[best];
    // Every strike a little different: up to about 0.8 cents.
    tune(s, kPeriod[midi] + (kPeriod[midi] >> 12) * (dice(v.noise) >> 13));
    s.target = s.period;
    s.feedback = feedback_of(s.period, midi, false);
    bright = bright < 6000 ? 6000 : bright > 32767 ? 32767 : bright;
    // The loop low-pass: the string's own damping, brighter picks ring brighter.
    s.loop_c = 20000 + (bright >> 2);
    if (s.loop_c > 30500) s.loop_c = 30500;
    s.low = 0;
    s.gain = gain < 0 ? 0 : gain > 32767 ? 32767 : gain;
    s.fade = 0;
    s.delay = delay;
    s.kill = 0;
    s.damp = damp;
    // The pick: a burst one period long (half of it for a hard pick), its colour from brightness.
    s.exc_left = s.period >> (soft ? 8 : 9);
    if (s.exc_left < 8) s.exc_left = 8;
    s.exc_amp = 30000;
    s.exc_c = soft ? bright >> 2 : bright;
    if (damp < 32767) s.exc_c = s.exc_c * 3 >> 2;
    s.exc_low = 0;
    s.write = 0;
    s.quiet = 0;
    u32* w = reinterpret_cast<u32*>(s.line);
    for (u32 i = 0; i < kLine / 2u; ++i) w[i] = 0;
    v.on_string[string] = i32(best);
    v.live = 1;
}

// Play one stroke of the pattern on the current chord. `tick` is the stroke's
// place in the pattern (96 per quarter), or kFree for a stroke off the grid.
const u32 kFree = 0xffffu;
const unsigned char kOpen[kStrings] = {40, 45, 50, 55, 59, 64};
// Mode: six chord types, then Notes (each key its own pitch), then Lead (mono).
const u32 kModeCount = 8, kNotesMode = 6, kLeadMode = 7;
u32 roll(Voice& v) { return xorshift(v.noise) & 1023u; }
void power(Voice& v, u32 kind, i32 vel, u32 human10, u32 tick);
void stroke(Voice& v, u32 kind, i32 vel, u32 human10, u32 strum10, u32 tick) {
    if (kind == kPow || kind == kPalm) { power(v, kind, vel, human10, tick); return; }
    // The keyboard octave picks the register: low shapes with the bass below it, the
    // full shapes in the middle, upper-position four-string shapes above.
    const u32 slot = (v.mode * 12u + v.key) * 12u + v.chord;
    const unsigned char* chord = v.light == 0u ? kChordsLowRows[kChordsLowIndex[slot]]
                               : v.light == 2u ? kChordsHighRows[kChordsHighIndex[slot]] : kChordsRows[kChordsIndex[slot]];
    u32 list[kStrings], count = 0;
    for (u32 i = 0; i < kStrings; ++i)
        if (chord[i]) list[count++] = i;
    if (!count) return;
    ++v.strums;  // the strumming hand's strokes, missed ones included
    const i32 h = i32(human10);
    const bool timed = tick != kFree, onbeat = timed && tick % 96u == 0;
    const u32 inbar = tick % 384u;
    const bool upk = kind == kUp || kind == kMuteUp;
    // Ghost and missed strokes: the hand keeps moving, but an offbeat up sometimes
    // only brushes the strings or misses them.
    bool open = false;
    if (timed && upk && !onbeat) {
        const u32 r = roll(v);
        if (r < u32(h) * 60u / 1023u) return;
        if (r < u32(h) * 220u / 1023u) vel = vel * 2 / 5;
        // The last eighth of the bar: the fretting hand lifts early for the next
        // chord, so the up catches open strings, lightly.
        if (kind == kUp && inbar >= 336u && roll(v) < u32(h) * 420u / 1023u) { open = true; vel = vel * 3 / 4; }
    }
    // Accents: beat 1 and the backbeats lean in, offbeats sit back (on top of the pattern's own levels).
    if (timed && !(v.picking && kind >= kArp)) {  // picking patterns carry their own accents
        const i32 acc = inbar == 0 ? 150 : (inbar == 96u || inbar == 288u) ? 90 : onbeat ? 30 : -70;
        vel = vel * (1024 + acc * h / 1023) >> 10;
        // Picked sixteenths between the eighths sit back further; fingers vary more than the thumb.
        if (v.picking && kind >= kArp) {
            if (tick % 48u == 24u) vel = vel * (1024 - 90 * h / 1023) >> 10;
            if (kind >= kTop) vel += dice(v.noise) * h / 16384 * 10 / 1023;
        }
    }
    // Phrase swells: a rise and fall over four bars plus a slow random drift.
    {
        const i32 ph = i32((v.cycle_base + (timed ? tick : 0u)) % 1536u);
        const i32 tri = (ph < 768 ? ph : 1536 - ph) - 384;  // +-384
        v.dyn = v.dyn - (v.dyn >> 2) + (dice(v.noise) >> 2);
        vel = vel * (1024 + (tri * h / 1023 * 150 >> 8) / 3 + (v.dyn >> 6) * h / 1023) >> 10;
    }
    if (upk) vel = vel * 7 >> 3;  // ups are lighter
    vel += dice(v.noise) * h / 16384 * (v.picking && kind >= kArp ? 10 : 20) / 1023;
    vel = vel < 30 ? 30 : vel > 255 ? 255 : vel;
    u32 first = 0;
    u32 from = first, to = count, order_up = 0;
    if (kind == kUp || kind == kMuteUp || kind == kLight) {
        from = count > 4u ? count - 4u : 0u;
        // Ups often catch only the top three strings, soft ones nearly always.
        if (kind != kLight && count - from > 3u && (vel < 130 || roll(v) < 400u + u32(h) * 300u / 1023u)) ++from;
        order_up = kind != kLight;
    } else if (kind == kBass) {
        to = first + 1u;
    } else if (kind >= kArp) {
        // kArp + n: the nth string up from the lowest the chord plays; kTop + n: down from the top.
        u32 k = kind >= kTop ? (count - 1u > kind - kTop ? count - 1u - (kind - kTop) : 0u) : first + (kind - kArp);
        if (k < first) k = first;
        if (k >= count) k = count - 1u;
        from = k; to = k + 1u;
    } else if (to - from > 4u) {
        // A full down strum sometimes misses the top string or skims past the bass.
        const u32 r = roll(v);
        if (r < u32(h) * 200u / 1023u) --to;
        else if (r > 1023u - u32(h) * 140u / 1023u) ++from;
    }
    const bool mute = kind == kMute || kind == kMuteUp;
    // A full strum: strings outside the shape stop ringing (the fretting hand lifts).
    // Strings in the shape the pick skipped ring on.
    if (kind == kDown || kind == kMute) {
        for (u32 i = 0; i < kStrings; ++i) {
            const i32 o = v.on_string[i];
            if (!chord[i] && o >= 0 && v.slots[o].gain && !v.slots[o].fade) v.slots[o].damp = 30500;
        }
        // The pick catching the strings; fingers only a faint flesh brush.
        v.chuck += v.finger ? vel / 2 : vel * h / 1023 * 3;
    }
    // A chuck damps everything already ringing and adds the palm's noise.
    if (mute) {
        for (u32 i = 0; i < kSlots; ++i)
            if (v.slots[i].gain && v.slots[i].damp > 28800) v.slots[i].damp = 28800;
        v.chuck = vel * (v.finger ? 22 : 36);  // a thumb's palm is softer
    }
    const u32 n = to - from;
    i32 spread = n > 1u ? spread_of(strum10, u32(vel), kind) : 0;
    const bool finger = v.finger != 0;
    // Each stroke its own speed: quick flicks to lazy rakes. A thumb sweep is
    // slower and steadier.
    if (finger && n > 1u) spread = spread * 13 / 8 + 600;
    spread = spread * (1024 + (dice(v.noise) >> 4) * h / 1023 * (finger ? 2 : 3) / 10) >> 10;
    // Brightness follows the pick: harder is brighter, ups thinner and brighter,
    // chucks dull. Fingers are warmer; nails on the ups brighten them a little.
    i32 bright = finger ? 8500 + vel * 58 + (upk ? 4500 : 0) - (mute ? 4000 : 0)
                        : 11000 + vel * 78 + (upk ? 3500 : 0) - (mute ? 6000 : 0);
    const bool single = kind >= kArp || kind == kBass;
    // Fingerpicked notes are flesh; picking patterns pick with fingers even in Pick.
    if (single && finger) bright = 9500 + vel * 66;
    if (single && v.picking) bright = 6500 + vel * 48;  // warm and dark, opening a little with force
    // Low register a little darker, high a little brighter.
    bright = v.light == 0u ? bright * 13 / 16 : v.light == 2u ? bright * 17 / 16 : bright;
    const u32 soft = single && v.picking ? 1u : 0u;
    for (u32 j = 0; j < n; ++j) {
        const u32 at = order_up ? to - 1u - j : from + j;
        const u32 string = list[at];
        // The hand speeds up through the strum: gaps shrink from 1.3x to 0.7x.
        i32 delay = 0;
        if (n > 1u) {
            const i32 t = i32(j) * 1024 / i32(n - 1u);
            delay = spread * (t * (1331 - (307 * t >> 10)) >> 10) >> 10;
            delay += dice(v.noise) * h / 16384 * (spread / i32(n) >> 2) / 1023;
        }
        if (delay < 0) delay = 0;
        // Level: the stroke's velocity tapering across the strum, down strums
        // leaning on the low strings, ups fading as they reach down.
        i32 g = vel * 118;  // Q15 at velocity 255 is about 0.92
        if (finger) g = order_up ? g * (64 - i32(j) * 5) >> 6 : g * (64 - i32(j)) >> 6;  // more even
        else g = order_up ? g * (32 - i32(j) * 5) >> 5 : g * (32 - i32(j) * 3 / 2) >> 5;
        if (!single) g = g * (vel + 170) / 425;  // softer strokes fall away faster: wider dynamics
        if (single) g = vel * 122;
        if (single && v.picking) g = vel * vel * 3 >> 2;  // a squared curve: ghosts far below accents
        g += (g >> 10) * ((dice(v.noise) * h * 2 >> 14) >> (finger ? 5 : 4));  // up to +-12 percent, 6 with fingers
        if (open) g = g * 3 >> 2;
        const u32 midi = open ? kOpen[string] : chord[string];
        pluck(v, string, midi, g, u32(delay), mute ? 26800 : 32767, bright - i32(j) * 700 + (dice(v.noise) >> 4), soft);
    }
}

// A riff stroke: the chord's root as a power chord (root, fifth, octave), the
// root on the low E string, or on the A string above the 7th fret. The high
// register moves it up a string set. kPalm is the same shape palm muted.
void power(Voice& v, u32 kind, i32 vel, u32 human10, u32 tick) {
    const u32 slot = (v.mode * 12u + v.key) * 12u + v.chord;
    const unsigned char* chord = kChordsRows[kChordsIndex[slot]];
    u32 low = 0xffu;
    for (u32 i = 0; i < kStrings; ++i)
        if (chord[i] && chord[i] < low) low = chord[i];
    if (low == 0xffu) return;
    ++v.strums;
    const i32 h = i32(human10);
    const bool palm = kind == kPalm, timed = tick != kFree;
    if (timed) {
        const u32 inbar = tick % 384u;
        const i32 acc = inbar == 0 ? 120 : tick % 96u == 0 ? 50 : -30;
        vel = vel * (1024 + acc * h / 1023) >> 10;
    }
    vel += dice(v.noise) * h / 16384 * 18 / 1023;
    vel = vel < 30 ? 30 : vel > 255 ? 255 : vel;
    const u32 pc = low % 12u;
    u32 root = 0, fret = (pc + 8u) % 12u;  // fret on the low E (E is 4)
    if (fret > 7u) { root = 1; fret = (pc + 3u) % 12u; }  // on the A (A is 9)
    if (v.light == 2u && root < 2u) { ++root; fret = fret >= 5u ? fret - 5u : fret + 7u; }
    const u32 midi = u32(kOpen[root]) + fret;
    const u32 notes[3] = {midi, midi + 7u, midi + 12u};
    const u32 strings = v.light == 0u ? 2u : 3u;  // the low register: root and fifth, heavier
    // The fretting hand lets every other string stop.
    for (u32 i = 0; i < kStrings; ++i) {
        const i32 o = v.on_string[i];
        if ((i < root || i >= root + strings) && o >= 0 && v.slots[o].gain && !v.slots[o].fade) v.slots[o].damp = 30000;
    }
    if (palm) v.chuck += vel * 10;
    const i32 spread = i32(60u + (u32(vel) >> 2));  // a quick downstroke, about 2 to 3 ms
    for (u32 j = 0; j < strings; ++j) {
        i32 g = vel * (palm ? 120 : 112);
        g += (g >> 10) * ((dice(v.noise) * h * 2 >> 14) >> 5);
        const i32 bright = palm ? 9000 + vel * 30 : 14000 + vel * 70 - i32(j) * 900;
        pluck(v, root + j, notes[j], g, u32(spread * i32(j)), palm ? 29500 : 32767, bright + (dice(v.noise) >> 4), 0u);
    }
}

// The time of an event in Q16 ticks: its tick, a human drift (up to 8 ms) and
// the strum's lead (a strum starts a third of its spread before the beat).
i32 event_time(Voice& v, const Event& e, u32 human10, u32 strum10) {
    i32 t = i32(e.tick) << 16;
    const i32 h = i32(human10);
    // Push and pull: a smooth random walk (the player drifts ahead and behind the
    // beat for a few strokes at a time), a little white jitter, downbeats held
    // tighter than offbeats, and offbeat ups laid back. In ms x16.
    v.walk = v.walk - (v.walk >> 3) + (dice(v.noise) >> 3);  // about +-2,400 typical
    i32 ms16 = (v.walk >> 4) * h / 1023 * 112 >> 8;          // about 4 ms typical at full
    ms16 += dice(v.noise) * h / 16384 * 24 / 1023;            // +-1.5 ms
    if (e.tick % 384u == 0) ms16 = ms16 / 3;
    else if (e.tick % 96u == 0) ms16 = ms16 / 2;
    if ((e.kind == kUp || e.kind == kMuteUp || e.kind == kLight) && e.tick % 96u) ms16 += 56 * h / 1023;  // up to 3.5 ms late
    if (!v.picking || e.kind < kArp) {
        // Strums: the same kind of groove map, more gently. Half the random drift,
        // each stroke's own push or lay-back, and a little phrase breathing.
        ms16 = ms16 / 2 + i32(e.push) * 16 * (h + 512) / 870;
        const i32 ph = i32(e.tick % 768u);
        ms16 -= ((ph < 384 ? ph : 768 - ph) - 192) * h / 1023 * 24 / 192;
    }
    if (v.picking && e.kind >= kArp) {
        // A groove map: each note's own push or lay-back (ms, from the pattern),
        // a quieter random part, and the phrase breathing (rushing a little
        // into the middle of the two bars, settling at the ends).
        ms16 = e.kind < kTop ? ms16 / 4 : ms16 / 2;
        ms16 += i32(e.push) * 16 * (h + 512) / 870;
        const i32 ph = i32(e.tick % 768u);
        ms16 -= ((ph < 384 ? ph : 768 - ph) - 192) * h / 1023 * 40 / 192;
        // The second and fourth sixteenths of each beat swing late (about 56 to 58 percent).
        if (e.tick % 48u == 24u) t += (3 << 16) + (i32(h) << 6);
    }
    t += (ms16 * 2822 >> 10) * i32(v.advance >> 6) >> 6;
    if (e.kind < kBass) t -= samples_to_ticks(v, spread_of(strum10, e.vel, e.kind) / 3);
    return t;
}
u32 seek(const Pattern& g, i32 position) {
    u32 i = 0;
    while (i < g.count && (i32(kEvents[g.first + i].tick) << 16) < position) ++i;
    return i;
}
// Point the clock at the transport (or keep the internal clock) and find the next event.
void locate(Voice& v, u32 human10, u32 strum10, u32 ticks) {
    const Pattern& g = kPatterns[v.pattern];
    v.clock_ticks = ticks;
    v.clock_frac = 0;
    v.cycle_base = ticks - ticks % g.length;
    const i32 into = i32(ticks - v.cycle_base) << 16;
    v.event = seek(g, into);
    v.next_cycle = 0;
    if (v.event >= g.count) { v.event = 0; v.next_cycle = i32(g.length) << 16; }
    v.next_time = v.next_cycle + event_time(v, kEvents[g.first + v.event], human10, strum10);
    if (v.next_time < into) v.next_time = into;
}
// The stroke used to come in between pattern events (a fresh key or a late chord change).
// Step past the current event (the pattern goes on from the next).
void advance_event(Voice& v, u32 human10, u32 strum10) {
    const Pattern& g = kPatterns[v.pattern];
    if (++v.event >= g.count) { v.event = 0; v.next_cycle += i32(g.length) << 16; }
    v.next_time = v.next_cycle + event_time(v, kEvents[g.first + v.event], human10, strum10);
}
// The absolute tick of the next event.
u32 next_abs(const Voice& v) { return v.cycle_base + u32(v.next_cycle >> 16) + kEvents[kPatterns[v.pattern].first + v.event].tick; }
// A held key changes chord: the old chord rings on, fading gently, until the next step strikes the new one.
void soften(Voice& v) {
    for (u32 i = 0; i < kSlots; ++i)
        if (v.slots[i].gain && v.slots[i].damp > 32650) v.slots[i].damp = 32650;
}
u32 entry_kind(u32 pattern) { return is_riff(pattern) ? u32(kPow) : pattern == 7u || is_picking(pattern) ? u32(kArp) : pattern == 5u || pattern == 19u ? u32(kBass) : u32(kDown); }
// The event most recently due before `position`, and how long ago (Q16 ticks); -1 if none this cycle.
i32 since_last(const Voice& v, i32 position, u32& index) {
    const Pattern& g = kPatterns[v.pattern];
    i32 best = -1;
    for (u32 i = 0; i < g.count; ++i) {
        const i32 t = i32(kEvents[g.first + i].tick) << 16;
        if (t <= position) { best = position - t; index = i; }
    }
    if (best < 0 && g.count) {  // wrap: the last event of the previous cycle
        index = g.count - 1u;
        best = position + (i32(g.length) << 16) - (i32(kEvents[g.first + index].tick) << 16);
    }
    return best;
}

// Mix the strings and run the bus over [from, to): highpass, tone, room, tape.
void play(Voice& v, opxy::Output out, u32 from, u32 to, opxy::Parameters p) {
    if (!v.live) {
        for (u32 i = from; i < to; ++i) out[i] = 0;
        return;
    }
    const u32 drive10 = slot10(p, 6), room10 = slot10(p, 5);
    const u32 m = enum_step(p, 1, kModeCount);
    const i32 loud_gain = kLoud_electric[m == kLeadMode ? 3u : m == kNotesMode ? 2u : v.picking ? 1u : 0u];
    // Drive: Q10, 0.5x (clean) to about 26x (crunch) into the clip, made up so it stays level.
    const i32 drive = 512 + i32(drive10 * drive10 / 40u);
    const i32 makeup = drive10 < 256u ? 1024 + i32(256u - drive10) * 3 : 1024 - i32(drive10 - 256u) * 5 / 8;
    i32 ca = v.cab_a, cb = v.cab_b;
    const i32 wet = i32(room10) * 18;                     // Q15, up to about 0.56
    const i32 g = v.tone_g, boost = v.tone_boost;
    i32 low = v.tone_low, hp = v.hp, la = v.room_lpa, lb = v.room_lpb;
    i32 chuck = v.chuck, clp = v.chuck_lp, cbp = v.chuck_bp;
    u32 ri = v.room_i, rj = v.room_j, rk = v.room_k;
    // Kit 021: the strings are summed slot by slot into a block buffer, each
    // slot's state held in registers for the whole run, then the bus runs per
    // sample. Integer sums do not depend on order, so the output is bit for
    // bit kit 020's.
    i32 acc[64];
    for (u32 i = from; i < to; ++i) acc[i] = 0;
    for (u32 k = 0; k < kSlots; ++k) {
        Slot& s = v.slots[k];
        if (!s.gain) continue;
        u32 i = from;
        if (s.delay) {
            const u32 wait = to - from;
            if (s.delay >= wait) { s.delay -= wait; continue; }
            i += s.delay; s.delay = 0;
        }
        // The loop: read one period back (Q8, linear), low-pass, feed back, add the pick.
        const i32 lag = ((32768 - s.loop_c) << 8) / s.loop_c;  // the low-pass's delay, Q8
        i32 rd = s.period - lag - 256;
        if (rd < 512) rd = 512;
        const u32 whole = u32(rd >> 8);
        const i32 frac = rd & 255;
        const u32 pick = (whole >> 3) + 1u;  // the pickup sits near the bridge
        const i32 c = s.loop_c, fb = s.feedback, fade = s.fade;
        i32 gain = s.gain, lowp = s.low, el = s.exc_low, left = s.exc_left;
        const i32 ec = s.exc_c, ea = s.exc_amp;
        u32 w = s.write, kill = s.kill, noise = v.noise;
        i32 peak = 0;
        opxy::i16* line = s.line;
        // The delay stays between two samples and one ring minus four.
        // The write cannot change the tap we carry to the next sample.
        i32 x1 = line[(w - whole - 1u) & kLineMask];
        for (; i < to; ++i) {
            const i32 x0 = line[(w - whole) & kLineMask];
            const i32 x = x0 + (((x1 - x0) * frac) >> 8);
            x1 = x0;
            lowp += ((x - lowp) * c) >> 15;
            i32 y = (lowp * fb) >> 16;
            if (left > 0) {
                noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
                el += (((i32(noise) >> 17) - el) * ec) >> 15;
                y += (el * ea) >> 14;
                --left;
            }
            y = y > 32767 ? 32767 : y < -32767 ? -32767 : y;
            line[w & kLineMask] = opxy::i16(y);
            ++w;
            const i32 o = y - (i32(line[(w - pick) & kLineMask]) >> 1);
            peak |= y < 0 ? -y : y;
            acc[i] += (o * gain) >> 3;
            if (fade) {
                if (kill) --kill;
                else { gain -= fade; if (gain <= 0) { gain = 0; ++i; break; } }
            }
        }
        if (left <= 0 && peak < 24) { if (++s.quiet > 8u) gain = 0; } else s.quiet = 0;
        s.gain = gain; s.low = lowp; s.exc_low = el; s.exc_left = left; s.write = w; s.kill = kill;
        v.noise = noise ? noise : 1u;
    }
    for (u32 i = from; i < to; ++i) {
        i32 x = acc[i];
        if (chuck) {  // the palm's thud: noise band-passed around 1 to 3 kHz
            const i32 n = i32(xorshift(v.noise)) >> 8;
            clp += (n - clp) >> 2;
            cbp += (clp - cbp) >> 4;
            x += ((clp - cbp) >> 10) * chuck >> 3;
        }
        hp += (x - hp) >> 8;  // highpass about 27 Hz: no rumble
        x -= hp;
        low += multiply(x - low, g);
        i32 y = boost ? x + ((x - low) >> 10) * boost : low;
        if (wet) {
            // Room: two damped combs (25 and 34 ms) and a short diffuser, stored at 16 bits.
            const i32 ca = i32(v.comb_a[ri]) << 12, cb = i32(v.comb_b[rj]) << 12;
            la += (ca - la) >> 2;
            lb += (cb - lb) >> 1;
            i32 fa = (y >> 1) + (la >> 1) + (la >> 4);  // feedback 0.5625
            i32 fb = (y >> 1) + (lb >> 2) + (lb >> 3);  // 0.375
            fa >>= 12; fb >>= 12;
            v.comb_a[ri] = opxy::i16(fa > 32767 ? 32767 : fa < -32768 ? -32768 : fa);
            v.comb_b[rj] = opxy::i16(fb > 32767 ? 32767 : fb < -32768 ? -32768 : fb);
            if (++ri >= kCombA) ri = 0;
            if (++rj >= kCombB) rj = 0;
            const i32 mix = (la + lb) >> 1;
            const i32 d = i32(v.diffuse[rk]) << 12;
            const i32 in = mix - (d >> 1);
            const i32 w = d + (in >> 1);
            const i32 st = in >> 12;
            v.diffuse[rk] = opxy::i16(st > 32767 ? 32767 : st < -32768 ? -32768 : st);
            if (++rk >= kDiffuse) rk = 0;
            y += (w >> 15) * wet;
        }
        // The amp: drive into a cubic soft clip, then a two-pole speaker cabinet.
        y = y > 536870911 ? 536870911 : y < -536870911 ? -536870911 : y;
        i32 d = (y >> 12) * drive;
        d = d > 50331647 ? 50331647 : d < -50331647 ? -50331647 : d;
        d <<= 5;
        i32 c = d - multiply(multiply(d, d), d) / 3;  // at most 0.61 of full scale
        c = (c >> 10) * makeup;
        ca += (c - ca) >> 1;
        cb += (ca - cb) >> 1;
        c = cb;
        // Kit 019: x 1.125 (under 0.69 of full scale), then the make-up
        // into the soft ceiling (-1 dBFS).
        out[i] = loud::out(c + (c >> 3), loud_gain);
    }
    v.tone_low = low; v.hp = hp; v.room_lpa = la; v.room_lpb = lb;
    v.room_i = ri; v.room_j = rj; v.room_k = rk;
    v.chuck_lp = clp; v.chuck_bp = cbp;
    v.cab_a = ca; v.cab_b = cb;
}

// Per block: damping, the tone filter, retire silence.
void block_update(Voice& v, opxy::Parameters p) {
    const u32 drive10 = slot10(p, 6);
    bool any = false;
    for (u32 k = 0; k < kSlots; ++k) {
        Slot& s = v.slots[k];
        if (!s.gain) continue;
        any = true;
        if (s.damp < 32767) {
            // A damped string: the gain falls and the loop darkens under the palm.
            s.gain = (s.gain * s.damp) >> 15; if (s.gain < 4) s.gain = 0;
            if (s.loop_c > 9000) s.loop_c -= (s.loop_c - 9000) >> 3;
        } else if (s.fade && !s.kill) {
            if (s.loop_c > 9000) s.loop_c -= (s.loop_c - 9000) >> 4;
        }
    }
    v.chuck = (v.chuck * 28000) >> 15;  // the hand's noise dies away, not off
    // Tone: dark to open, then a presence lift.
    const i32 touch = i32(slot10(p, 4));
    i32 t10 = touch - i32(drive10 >> 4);  // drive darkens a little
    t10 = t10 < 0 ? 0 : t10 > 1023 ? 1023 : t10;
    if (t10 >= 512) {
        v.tone_g = kSvf[600] >> 1;
        v.tone_boost = (t10 - 512) * 2;
    } else {
        const u32 hz = 1500u + u32(t10 * t10) * 66u / 1000u;  // 1.5 kHz to about 18.8 kHz
        const u32 idx = (hz * 6087u) >> 16;
        v.tone_g = idx >= 1024u ? 2147483647 : kSvf[idx] >> 1;
        v.tone_boost = 0;
    }
    if (any) v.live = 500; else if (v.live) --v.live;  // the room rings out about 0.7 s
}
}

const u32 kClockGrace = 200;  // blocks

inline void initialize(Voice& voice, Shared&, opxy::u32 owner) {
    voice.me = owner;
    for (u32 i = 0; i < kSlots; ++i) { voice.slots[i].gain = 0; voice.slots[i].fade = 0; voice.slots[i].kill = 0; voice.slots[i].damp = 32767; voice.slots[i].period = 256 << 8; }
    voice.cab_a = voice.cab_b = 0;
    voice.bend = 256 << 8;
    voice.has_chord = 0;
    voice.chuck = voice.chuck_lp = voice.chuck_bp = 0;
    voice.nstring = 0xffu;
    voice.noise = 0x9e3779b9u ^ (owner * 2654435761u);
    if (!voice.noise) voice.noise = 1;
    voice.started = 0;
    voice.live = 0;
    voice.walk = 0;
    voice.dyn = 0;
    for (u32 i = 0; i < kStrings; ++i) voice.on_string[i] = -1;
}

inline void start(Voice& voice, Shared&, opxy::u32) {
    voice.started = 0;
}

inline void destroy(Voice& voice, Shared& shared, opxy::u32 owner) {
    if (voice.nstring < kStrings && shared.owner[voice.nstring] == owner) shared.owner[voice.nstring] = 0;
    voice.nstring = 0xffu;
    // The leading voice is gone: the next key starts the pattern afresh.
    if (shared.leader == owner) { shared.leader = 0; shared.clock_ok = 0; }
}

namespace {
// The block's work, outside the inline entry point so the compiler emits it
// once in .text (an out-of-line inline function would land in a COMDAT group,
// which the browser linker does not take).
// Notes mode: the key's own pitch as one plucked string. The lowest comfortable
// fret wins, a string another held note is ringing is avoided, and a repeated
// note sometimes moves to the neighbouring string. Every strike differs a little:
// start point, onset, brightness, a cent or two of pitch, level and pluck noise.
void notes_block(Voice& v, Shared& sh, opxy::Output output, opxy::Parameters p, opxy::Pitch pitch) {
    if (v.started != 2u) {
        v.started = 2u;
        for (u32 i = 0; i < kSlots; ++i)  // a strum still ringing in this voice hands over
            if (v.slots[i].gain && !v.slots[i].fade) v.slots[i].fade = v.slots[i].gain / 2400 + 1;
        u32 name; i32 octave;
        note_of(pitch[0], name, octave);
        i32 midi = 60 + octave * 12 + i32(name);
        while (midi < 40) midi += 12;
        while (midi > 88) midi -= 12;
        u32 best = 0xffu, next = 0xffu;
        i32 cb = 1 << 20, cn = 1 << 20;
        for (u32 s = 0; s < kStrings; ++s) {
            const i32 fret = midi - i32(kOpen[s]);
            if (fret < 0 || fret > 15) continue;
            i32 cost = fret <= 5 ? fret : 5 + (fret - 5) * 3;
            if (sh.owner[s] && sh.owner[s] != v.me) cost += 40;  // held by another note
            if (cost < cb) { cn = cb; next = best; cb = cost; best = s; }
            else if (cost < cn) { cn = cost; next = s; }
        }
        if (best == 0xffu) best = 5u;
        if (u32(midi) == sh.last_midi && best == sh.last_string && next != 0xffu && cn - cb <= 12 && (xorshift(v.noise) % 3u) == 0u)
            best = next;  // the same note again, this time on the neighbouring string
        if (v.nstring < kStrings && v.nstring != best && sh.owner[v.nstring] == v.me) sh.owner[v.nstring] = 0;
        if (sh.owner[best] && sh.owner[best] != v.me) ++sh.serial[best];  // that voice's note fades out
        sh.owner[best] = v.me;
        v.nstring = best;
        v.nserial = sh.serial[best];
        v.nmidi = u32(midi);
        const bool finger = false;
        const i32 vel = 200 + (dice(v.noise) >> 10);  // the device's velocity scales the level
        i32 g = vel * 122;
        g += (g >> 10) * (dice(v.noise) >> 8);  // about +-0.5 dB
        const i32 bright = (finger ? 6500 + vel * 48 : 11000 + vel * 78) + (dice(v.noise) >> 3);
        pluck(v, best, u32(midi), g, 0, 32767, bright, 0u);
        ++sh.count;
        v.chuck += (vel * (finger ? 1 : 3) >> 1) * (768 + (xorshift(v.noise) & 511u)) >> 10;  // the pluck's own noise
        sh.last_midi = u32(midi);
        sh.last_string = best;
    } else if (v.nstring < kStrings && sh.serial[v.nstring] != v.nserial) {
        // Another note took this string: hand over the 016f way (55 ms same note, 25 ms new fret).
        v.nserial = sh.serial[v.nstring];
        const bool same = sh.last_midi == v.nmidi;
        for (u32 i = 0; i < kSlots; ++i)
            if (v.slots[i].gain && !v.slots[i].fade) v.slots[i].fade = v.slots[i].gain / (same ? 2400 : 1100) + 1;
        if (sh.owner[v.nstring] == v.me) sh.owner[v.nstring] = 0;
        v.nstring = 0xffu;
    }
    block_update(v, p);
    play(v, output, 0, 64, p);
}

// Lead: one string, mono. A fresh note picks; a pitch change while held (the
// OS legato) slides there at the Strum time with a light tap of the fretting
// hand; small changes (the pitch bend) follow at once. Vibrato comes in after
// about a quarter second, at 5.5 Hz, Human setting its depth (up to 35 cents).
i32 period_of(u32 increment) {
    if (increment < 65536u) return kMaxPeriod;
    const i32 p = i32(0xFFFFFFFFu / (increment >> 8));
    return p < kMinPeriod ? kMinPeriod : p > kMaxPeriod ? kMaxPeriod : p;
}
void lead_block(Voice& v, opxy::Output output, opxy::Parameters p, opxy::Pitch pitch) {
    const u32 inc = pitch[0];
    const i32 want = period_of(inc);
    u32 name; i32 octave;
    note_of(inc, name, octave);
    i32 midi = 60 + octave * 12 + i32(name);
    midi = midi < 28 ? 28 : midi > 110 ? 110 : midi;
    i32 sl = v.on_string[5];
    if (v.started != 3u || sl < 0 || !v.slots[sl].gain || v.slots[sl].fade) {
        v.started = 3u;
        for (u32 i = 0; i < kSlots; ++i)
            if (v.slots[i].gain && !v.slots[i].fade) v.slots[i].fade = v.slots[i].gain / 900 + 1;
        const i32 vel = 210 + (dice(v.noise) >> 10);
        pluck(v, 5, u32(midi), vel * 118, 0, 32767, 15000 + vel * 50 + (dice(v.noise) >> 3), 0u);
        sl = v.on_string[5];
        Slot& s = v.slots[sl];
        tune(s, want);
        s.target = want;
        s.feedback = feedback_of(want, u32(midi), true);
        v.bend = want;
        v.last_input = inc;
        v.held = 0;
        v.vib_phase = 0;
    } else if (inc != v.last_input) {
        Slot& s = v.slots[sl];
        const u32 d = inc > v.last_input ? inc - v.last_input : v.last_input - inc;
        v.last_input = inc;
        if (d > (inc >> 4)) {
            // A new note held over: a slide, and the fretting hand's tap.
            s.target = want;
            s.exc_left = s.period >> 10;
            s.exc_amp = 9000;
            s.exc_c = 9000;
            s.feedback = feedback_of(want, u32(midi), true);
            v.held = 0;
        } else {
            s.target = want; v.bend = want;  // a bend: follow at once
        }
    }
    Slot& s = v.slots[sl];
    // The slide: Strum sets about 3 to 100 ms (the share of the gap closed per block, Q12).
    const i32 share = 4096 - i32(slot10(p, 7)) * 3900 / 1023;
    v.bend += (s.target - v.bend) / 64 * share >> 6;
    if (share >= 4096) v.bend = s.target;
    ++v.held;
    v.vib_phase += 34279600u;  // 5.5 Hz per 64-sample block
    i32 depth = 0;  // Q16 ratio, up to 35 cents (2.04 percent)
    if (v.held > 170u) {
        const i32 ramp = v.held > 470u ? 300 : i32(v.held) - 170;
        depth = i32(slot10(p, 3)) * 1337 / 1023 * ramp / 300;
    }
    const u32 ph = v.vib_phase >> 16;
    const i32 tri = i32(ph < 32768u ? ph : 65535u - ph) - 16384;  // +-16384
    const i32 vib = tri * depth >> 14;  // Q16
    tune(s, v.bend + ((v.bend >> 8) * vib >> 8));
    block_update(v, p);
    play(v, output, 0, 64, p);
}

void render_block(Voice& voice, Shared& shared, opxy::Output output, opxy::Parameters parameters,
                  opxy::Pitch pitch, const opxy::Transport& transport) {
    u32 bpm = transport.bpm_x10;
    if (bpm < 200u || bpm > 3000u) bpm = 1200u;
    if (bpm != voice.bpm_x10) { voice.bpm_x10 = bpm; voice.advance = block_advance(bpm); }
    const u32 human10 = slot10(parameters, 3), strum10 = slot10(parameters, 7);
    const u32 key = enum_step(parameters, 0, 12), mode = enum_step(parameters, 1, kModeCount);
    const u32 pattern = pattern_of_step(enum_step(parameters, 2, kPatternCount));
    voice.finger = 0;
    voice.picking = is_picking(pattern) ? 1u : 0u;
    if (mode == kNotesMode) { voice.picking = 0; notes_block(voice, shared, output, parameters, pitch); return; }
    if (mode == kLeadMode) { voice.picking = 0; lead_block(voice, output, parameters, pitch); return; }
    u32 name; i32 octave;
    note_of(pitch[0], name, octave);
    const u32 rel = (name + 12u - key) % 12u, light = octave < 0 ? 0u : octave == 0 ? 1u : 2u;  // register
    const u32 id = (mode * 12u + key) * 36u + rel * 3u + light;
    // 30 ms in Q16 ticks: a key this late for a step still catches it.
    i32 late = i32(bpm) * 315;
    if (late > (24 << 16)) late = 24 << 16;
    if (voice.started != 1u) {
        // A fresh key. On the voice still strumming (a mono legato key, a quick re-press):
        // the pattern goes on, and the new chord comes in on the next step.
        const bool own = voice.has_chord != 0 && voice.live != 0 && voice.me == shared.leader && shared.clock_ok != 0
                         && pattern == voice.pattern && pattern != kSingle
                         && !(transport.playing && (i32(transport.ticks96 - voice.clock_ticks) > 24 || i32(transport.ticks96 - voice.clock_ticks) < -24));
        voice.started = 1;
        if (own) {
            voice.mode = mode; voice.key = key; voice.chord = rel; voice.light = light;
            voice.has_chord = id + 1u;
            soften(voice);
        } else {
            // The clock: the transport when it runs; else the shared clock while any guitar
            // voice still sounds (another voice leading, or this one); else from zero.
            const bool ringing = voice.live != 0 && voice.has_chord;
            const bool shared_ok = shared.clock_ok != 0;
            const u32 from = transport.playing ? transport.ticks96 : shared_ok ? shared.clock : ringing ? voice.clock_ticks : 0u;
            const bool going = transport.playing || shared_ok;  // the pattern already running
            shared.leader = voice.me; shared.clock = from; shared.clock_ok = kClockGrace;
            voice.mode = mode; voice.key = key; voice.chord = rel; voice.light = light;
            voice.has_chord = id + 1u;
            voice.pattern = pattern;
            locate(voice, human10, strum10, from);
            voice.last_time = -1;
            // Steps the voice before this one already played stay played.
            for (u32 guard = 0; going && shared.struck && guard < 8u; ++guard) {
                const u32 a = next_abs(voice);
                if (a >= shared.struck || shared.struck - a > 96u) break;
                advance_event(voice, human10, strum10);
            }
            if (pattern == kSingle) {
                stroke(voice, kDown, 215, human10, strum10, kFree);
            } else {
                // Just late for a step: play it now. A long wait for the next: strum in now.
                const i32 position = i32(voice.clock_ticks - voice.cycle_base) << 16;
                u32 index = 0;
                const i32 ago = since_last(voice, position, index);
                const Pattern& g = kPatterns[pattern];
                const Event& e = kEvents[g.first + index];
                if (ago >= 0 && ago <= late) {
                    stroke(voice, e.kind, e.vel, human10, strum10, e.tick);
                    voice.last_time = position - ago;
                    shared.struck = from - u32(ago >> 16) + 1u;
                    if (voice.event == index && voice.next_cycle == 0) advance_event(voice, human10, strum10);  // struck now
                } else if (voice.next_time - position > late) {
                    stroke(voice, entry_kind(pattern), 175, human10, strum10, kFree);
                }
            }
        }
    } else {
        if (transport.playing) {
            const i32 drift = i32(transport.ticks96 - voice.clock_ticks);
            if (drift > 24 || drift < -24 || transport.ticks96 + kPatterns[voice.pattern].length < voice.cycle_base) {
                // The transport jumped: find the place again.
                locate(voice, human10, strum10, transport.ticks96); voice.last_time = -1;
            } else if (drift > 1 || drift < -1) {
                // A small slip: move the clock, keep the place in the pattern (no step
                // is played twice or skipped).
                voice.clock_ticks = transport.ticks96; voice.clock_frac = 0;
                if (voice.clock_ticks < voice.cycle_base) {  // back over the cycle's start
                    const u32 length = kPatterns[voice.pattern].length;
                    voice.cycle_base -= length;
                    voice.next_time += i32(length) << 16;
                    voice.next_cycle += i32(length) << 16;
                    voice.last_time += i32(length) << 16;
                }
            }
        }
        if (pattern != voice.pattern) {
            voice.pattern = pattern;
            locate(voice, human10, strum10, voice.clock_ticks);
        }
        if (id + 1u != voice.has_chord) {
            // A new key while held: the new chord on the next step, the pattern keeps its place.
            voice.has_chord = id + 1u;
            voice.mode = mode; voice.key = key; voice.chord = rel; voice.light = light;
            if (pattern == kSingle) {
                stroke(voice, kDown, 215, human10, strum10, kFree);
            } else {
                soften(voice);
                // Nothing struck for two beats and the next step far off: strum in now.
                const i32 position = (i32(voice.clock_ticks - voice.cycle_base) << 16) + i32(voice.clock_frac);
                if ((voice.last_time < 0 || position - voice.last_time > (192 << 16)) && voice.next_time - position > (24 << 16))
                    stroke(voice, entry_kind(pattern), 165, human10, strum10, kFree);
            }
        }
    }
    block_update(voice, parameters);
    const bool leads = voice.me == shared.leader;
    if (pattern == kSingle || !leads) {  // a voice another key has taken over only rings out
        play(voice, output, 0, 64, parameters);
    } else {
        const Pattern& g = kPatterns[voice.pattern];
        const i32 position = (i32(voice.clock_ticks - voice.cycle_base) << 16) + i32(voice.clock_frac);
        const i32 end = position + i32(voice.advance);
        u32 done = 0;
        for (unsigned guard = 0; guard < 8; ++guard) {
            if (voice.next_time >= end) break;
            u32 at = 0;
            if (voice.next_time > position) at = (u32(voice.next_time - position) * 64u) / voice.advance;
            if (at > 63u) at = 63u;
            if (at < done) at = done;
            play(voice, output, done, at, parameters);
            done = at;
            const Event& e = kEvents[g.first + voice.event];
            shared.struck = next_abs(voice) + 1u;  // the newest step played, for a key taking over
            stroke(voice, e.kind, e.vel, human10, strum10, e.tick);
            voice.last_time = voice.next_cycle + (i32(e.tick) << 16);
            advance_event(voice, human10, strum10);
        }
        play(voice, output, done, 64, parameters);
    }
    u32 frac = voice.clock_frac + voice.advance;
    voice.clock_ticks += frac >> 16;
    voice.clock_frac = frac & 65535u;
    // Each new cycle restarts the pattern clock (positions stay small).
    const u32 length = kPatterns[voice.pattern].length;
    if (voice.clock_ticks - voice.cycle_base >= length) {
        voice.cycle_base += length;
        voice.next_time -= i32(length) << 16;
        voice.next_cycle -= i32(length) << 16;
        voice.last_time -= i32(length) << 16;
    }
    if (leads) {
        shared.clock = voice.clock_ticks;
        // Sounding: the clock stays good. Silent for about 0.3 s: the next key starts afresh.
        if (voice.live) shared.clock_ok = kClockGrace; else if (shared.clock_ok) --shared.clock_ok;
    }
}
}

inline void render(Voice& voice, Shared& shared, opxy::u32, opxy::Output output, opxy::Parameters parameters,
                   opxy::Pitch pitch, const opxy::Transport& transport) {
    render_block(voice, shared, output, parameters, pitch, transport);
}
}
