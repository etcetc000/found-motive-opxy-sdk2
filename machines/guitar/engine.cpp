#include "core.h"
#include "tables.hpp"
#include "samples_pack.hpp"  // kit 028: samples.hpp with packed shifts
#include "chords_pack.hpp"   // kit 028: chords.hpp and chords_reg.hpp as rows plus index
#include "patterns.hpp"
#include "loud.hpp"

// Kit 019 make-up: strums +8 dB, fingerpicking patterns (sparser) +10 dB,
// Notes +4 dB (its voices sum, so chords would pass full scale).
namespace { const opxy::i32 kLoud_guitar[3] = {loud::gain_q31(2.5119), loud::gain_q31(3.1623), loud::gain_q31(1.5849)}; }
#include <opxy/math/Q31.hpp>

// Guitar (kit 016): a sampled steel-string acoustic (Martin HD28 Vintage,
// recorded by Jeff Learman for the Discord SFZ GM Bank, CC0; baked by
// tools/kit016_guitar.py with every note retuned to the cent) strumming real
// chord shapes. Key and Mode set the scale; each keyboard key plays the chord on
// that scale degree (keys outside the scale play a borrowed chord: bII, bIII,
// IV, bVI, bVII in major; bII, IV, V in minor), the upper octave a lighter
// voicing on the top four strings. Holding a key strums the chosen pattern
// locked to the song tempo and position like Shaker; changing keys changes the
// chord and keeps the pattern's place. Every strum spreads across the strings
// (down strums low to high, up strums high to low on the top strings), with
// muted chucks, and Human varies timing, spread and level. The bus is warm and
// close: Tone, a small Room, and Tape (soft saturation and a little wow).
// Original code and patterns. MIT, copyright 2026 Open-XY contributors. The SDK
// headers this file includes are Open-XY, MIT, copyright the Open-XY
// contributors (etcetc000).
namespace guitar {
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

// Start a string: MIDI note, gain Q15, after `delay` samples; the string's last note fades as it starts.
// `soft`: 0 a pick, 1 flesh (thumb or fingertip), 2 a fingernail brush.
void pluck(Voice& v, u32 string, u32 midi, i32 gain, u32 delay, i32 damp, i32 bright, u32 soft) {
    i32 old = v.on_string[string];
    u32 idx = midi < 28u ? 0u : midi - 28u;
    if (idx > 71u) idx = 71u;
    if (old >= 0 && v.slots[old].gain && !v.slots[old].fade) {
        // Re-striking a string: the pick stops it as it hits. The same note hands over
        // gently (about 12 ms, the old ring blending into the new attack); a new fret is quicker.
        v.slots[old].kill = delay;
        const bool same = v.slots[old].base_step == kStep[idx] || (v.slots[old].base_step >> 7) == (kStep[idx] >> 7);
        v.slots[old].fade = v.slots[old].gain / (same ? 2400 : 1100) + 1;  // about 55 or 25 ms
    }
    // A free slot, else the quietest one not ringing on a string.
    u32 best = 0, quiet = 0xffffffffu;
    for (u32 i = 0; i < kSlots; ++i) {
        const Slot& s = v.slots[i];
        if (!s.gain) { best = i; break; }
        bool owned = false;
        for (u32 k = 0; k < kStrings; ++k) owned |= v.on_string[k] == i32(i);
        const u32 q = u32(s.gain) + (owned ? 0x10000u : 0u);
        if (q < quiet) { quiet = q; best = i; }
    }
    const Note& n = kNotes[kPick[idx]];
    Slot& s = v.slots[best];
    // Round robin for the single velocity layer: up to about 0.8 cents and a start
    // up to half a millisecond into the attack, so no two strikes are identical.
    s.pos = (xorshift(v.noise) & 15u) << 16;
    s.base_step = s.step = kStep[idx] + u32(i32(kStep[idx] >> 12) * (dice(v.noise) >> 13));
    s.offset = n.head;
    s.end = kHeadFrames << 16;
    s.body = n.body;
    s.body_end = n.body_switch << 16;
    s.note = kPick[idx];
    s.shift = 16;
    s.gain = gain < 0 ? 0 : gain > 32767 ? 32767 : gain;
    s.fade = 0;
    s.delay = delay;
    s.kill = 0;
    s.damp = damp;
    s.lp = 0;
    bright = bright < 6000 ? 6000 : bright > 32767 ? 32767 : bright;
    // The onset. A pick: a half-millisecond ramp and a short darker start, which
    // takes the edge off the click. Flesh: start about 2 ms in, past the pick's
    // click, ramp in over 5 to 7 ms and open from dark over about 17 ms. A nail:
    // in between, a little brighter.
    const u32 r = xorshift(v.noise);
    u32 ramp;
    i32 from, blocks;
    // Fingerpicked (3): a flesh pad, 8 to 15 ms in, starting about 4 ms past the
    // click, opening slowly from very dark over about 45 ms.
    if (soft == 3u) { s.pos += (120u + (r & 31u)) << 16; ramp = 350u + ((r >> 5) & 255u) + ((r >> 13) & 63u); from = 4200; blocks = 30; }
    else if (soft == 1u) { s.pos += (80u + (r & 31u)) << 16; ramp = 300u + ((r >> 5) & 127u); from = 5500; blocks = 20; }
    else if (soft == 2u) { s.pos += (24u + (r & 15u)) << 16; ramp = 90u + ((r >> 5) & 31u); from = bright - 9000; blocks = 6; }
    else { ramp = 40u + ((r >> 5) & 15u); from = bright - 6500; blocks = 4; }
    if (from < 6000 && soft != 3u) from = 6000;
    if (from > bright) from = bright;
    s.bright = from;
    s.bright_to = bright;
    s.bright_step = (bright - from) / blocks + 1;
    s.env = 0;
    s.env_step = 32767 / i32(ramp) + 1;
    v.on_string[string] = i32(best);
    v.live = 1;
}

// Play one stroke of the pattern on the current chord. `tick` is the stroke's
// place in the pattern (96 per quarter), or kFree for a stroke off the grid.
const u32 kFree = 0xffffu;
const unsigned char kOpen[kStrings] = {40, 45, 50, 55, 59, 64};
// Mode: six chord types, then Notes (each key its own pitch).
const u32 kModeCount = 7, kNotesMode = 6;
u32 roll(Voice& v) { return xorshift(v.noise) & 1023u; }
void stroke(Voice& v, u32 kind, i32 vel, u32 human10, u32 strum10, u32 tick) {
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
    const u32 soft = single && v.picking ? 3u : (single && finger) || (finger && !upk) ? 1u : finger ? 2u : 0u;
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
u32 entry_kind(u32 pattern) { return pattern == 7u || is_picking(pattern) ? u32(kArp) : pattern == 5u || pattern == 19u ? u32(kBass) : u32(kDown); }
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
    const u32 tape10 = slot10(p, 6), room10 = slot10(p, 5);
    const i32 loud_gain = kLoud_guitar[enum_step(p, 1, kModeCount) == kNotesMode ? 2u : v.picking ? 1u : 0u];
    const i32 drive = 1024 + i32(tape10 * 3u);           // Q10, 1x to 4x into the clip
    const i32 makeup = 1024 - i32(tape10 * 9u / 16u);    // Q10, 1 to 0.44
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
        u32 pos = s.pos, step = s.step, end = s.end, offset = s.offset, shift = s.shift;
        i32 gain = s.gain, lp = s.lp, env = s.env;
        const i32 bright = s.bright >> 1, env_step = s.env_step, fade = s.fade;
        u32 kill = s.kill;
        if (env >= 32767 && !fade) {
            // Ringing freely (the common case): no ramp, no fade, until a segment ends.
            for (; i < to; ++i) {
                const u32 at = offset + (pos >> shift);
                const i32 a = i32(kMant[at]) << kSampleShift(at >> 4), b = i32(kMant[at + 1]) << kSampleShift((at + 1) >> 4);
                const i32 smp = a + (((b - a) * i32((pos >> (shift - 15u)) & 0x7fffu)) >> 15);
                lp += ((smp - lp) * bright) >> 14;
                acc[i] += (lp * gain) >> 4;
                pos += step;
                if (pos >= end) { ++i; goto boundary; }
            }
            goto done;
        boundary:
            if (offset == kNotes[s.note].head) {
                pos = (pos >> 2) * 3u; offset = s.body; end = s.body_end; step = (step * 3u) >> 2;
            } else if (offset == s.body) {
                const Note& n = kNotes[s.note];
                offset = n.tail; shift = 17; end = (n.tail_length - 2u) << 17;
            } else {
                gain = 0; goto done;
            }
        }
        for (; i < to; ++i) {
            const u32 at = offset + (pos >> shift);
            const i32 a = i32(kMant[at]) << kSampleShift(at >> 4), b = i32(kMant[at + 1]) << kSampleShift((at + 1) >> 4);
            const i32 smp = a + (((b - a) * i32((pos >> (shift - 15u)) & 0x7fffu)) >> 15);
            lp += ((smp - lp) * bright) >> 14;  // the note's own brightness
            if (env < 32767) {  // the attack ramp
                env += env_step;
                if (env > 32767) env = 32767;
                acc[i] += (lp * ((gain * (env >> 1)) >> 14)) >> 4;
            } else {
                acc[i] += (lp * gain) >> 4;
            }
            pos += step;
            if (fade) {
                if (kill) --kill;
                else { gain -= fade; if (gain < 0) gain = 0; }
            }
            if (pos >= end) {
                if (offset == kNotes[s.note].head) {  // head done: on to the 24 kHz body at the same moment
                    pos = (pos >> 2) * 3u;
                    offset = s.body;
                    end = s.body_end;
                    step = (step * 3u) >> 2;
                } else if (offset == s.body) {  // body done: on to the 12 kHz tail, same clock
                    const Note& n = kNotes[s.note];
                    offset = n.tail;
                    shift = 17;
                    end = (n.tail_length - 2u) << 17;
                } else {
                    gain = 0;
                }
            }
            if (!gain) { ++i; break; }  // silent from here on, as kit 020 skipped it
        }
    done:
        s.pos = pos; s.step = step; s.end = end; s.offset = offset; s.shift = shift;
        s.gain = gain; s.lp = lp; s.env = env; s.kill = kill;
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
        // Tape: drive into a cubic soft clip, made up so more Tape is warmer, not louder.
        y = y > 536870911 ? 536870911 : y < -536870911 ? -536870911 : y;
        i32 d = (y >> 12) * drive;
        d = d > 50331647 ? 50331647 : d < -50331647 ? -50331647 : d;
        d <<= 5;
        i32 c = d - multiply(multiply(d, d), d) / 3;  // at most 0.61 of full scale
        c = (c >> 10) * makeup;
        // Kit 019: x 1.125 (under 0.69 of full scale), then the make-up
        // into the soft ceiling (-1 dBFS).
        out[i] = loud::out(c + (c >> 3), loud_gain);
    }
    v.tone_low = low; v.hp = hp; v.room_lpa = la; v.room_lpb = lb;
    v.room_i = ri; v.room_j = rj; v.room_k = rk;
    v.chuck_lp = clp; v.chuck_bp = cbp;
}

// Per block: damping, tape wow on the string steps, the tone filter, retire silence.
void block_update(Voice& v, opxy::Parameters p) {
    const u32 tape10 = slot10(p, 6);
    // Wow: 0.55 Hz, up to +-4 cents at full Tape (+-1.2 at the default 30 percent).
    v.wow += 56u;  // of 65536 per block: 0.55 Hz
    const i32 tri = i32((v.wow & 0xffffu) < 0x8000u ? (v.wow & 0xffffu) : 0xffffu - (v.wow & 0xffffu)) - 0x4000;  // +-16384
    const i32 ratio = 32768 + (tri * i32(tape10) / 1023 * 76 >> 14);  // Q15, 4 cents is 76 of 32768
    bool any = false;
    for (u32 k = 0; k < kSlots; ++k) {
        Slot& s = v.slots[k];
        if (!s.gain) continue;
        any = true;
        if (s.damp < 32767) {
            // A damped string: a gentle gain fall and a low-pass closing as the hand settles.
            s.gain = (s.gain * s.damp) >> 15; if (s.gain < 4) s.gain = 0;
            s.bright_to = s.bright;
            if (s.bright > 4500) s.bright -= (s.bright - 4500) >> 4;
        } else if (s.fade && !s.kill) {
            s.bright_to = s.bright;  // a re-struck string darkens as it hands over
            if (s.bright > 4500) s.bright -= (s.bright - 4500) >> 4;
        }
        if (s.bright < s.bright_to) { s.bright += s.bright_step; if (s.bright > s.bright_to) s.bright = s.bright_to; }
        const u32 base = s.offset == s.body ? (s.base_step * 3u) >> 2 : s.offset == kNotes[s.note].head ? s.base_step : (s.base_step * 3u) >> 2;  // the tail runs on the body clock
        s.step = ((base >> 4) * u32(ratio)) >> 11;
    }
    v.chuck = (v.chuck * 28000) >> 15;  // the hand's noise dies away, not off
    // Touch: the lower half is Finger, the upper half Pick, each sweeping dark to
    // open. Fingers sit a little warmer.
    const i32 touch = i32(slot10(p, 4));
    i32 t10 = (touch < 512 ? touch * 2 - 110 : (touch - 512) * 2) - i32(tape10 >> 3);  // tape darkens a little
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
    for (u32 i = 0; i < kSlots; ++i) { voice.slots[i].gain = 0; voice.slots[i].fade = 0; voice.slots[i].kill = 0; voice.slots[i].damp = 32767; }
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
        const bool finger = v.finger != 0;
        const i32 vel = 200 + (dice(v.noise) >> 10);  // the device's velocity scales the level
        i32 g = vel * 122;
        g += (g >> 10) * (dice(v.noise) >> 8);  // about +-0.5 dB
        const i32 bright = (finger ? 6500 + vel * 48 : 11000 + vel * 78) + (dice(v.noise) >> 3);
        pluck(v, best, u32(midi), g, 0, 32767, bright, finger ? 3u : 0u);
        Slot& s = v.slots[v.on_string[best]];
        // Never the same strike twice: a start point that steps on each note and up to
        // about 2 cents of extra tuning.
        ++sh.count;
        s.pos += ((sh.count * 5u) & 15u) << 16;
        s.base_step = s.step = s.step + u32(i32(s.step >> 12) * (dice(v.noise) * 3 >> 14));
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

void render_block(Voice& voice, Shared& shared, opxy::Output output, opxy::Parameters parameters,
                  opxy::Pitch pitch, const opxy::Transport& transport) {
    u32 bpm = transport.bpm_x10;
    if (bpm < 200u || bpm > 3000u) bpm = 1200u;
    if (bpm != voice.bpm_x10) { voice.bpm_x10 = bpm; voice.advance = block_advance(bpm); }
    const u32 human10 = slot10(parameters, 3), strum10 = slot10(parameters, 7);
    const u32 key = enum_step(parameters, 0, 12), mode = enum_step(parameters, 1, kModeCount);
    const u32 pattern = pattern_of_step(enum_step(parameters, 2, kPatternCount));
    voice.finger = slot10(parameters, 4) < 512u ? 1u : 0u;
    voice.picking = is_picking(pattern) ? 1u : 0u;
    if (mode == kNotesMode) { voice.picking = 0; notes_block(voice, shared, output, parameters, pitch); return; }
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
