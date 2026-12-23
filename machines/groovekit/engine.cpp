#include "core.h"
#include "tables.hpp"
#include "samples.hpp"
#include "patterns.hpp"
#include "loud.hpp"

namespace { const opxy::i32 kLoud_groovekit = loud::gain_q31(2.2387); }  // +7 dB
#include <opxy/math/Q31.hpp>

// Groove Kit (kit 015): a sampled acoustic kit (CC0 recordings from
// Virtuosity Drums by Versilian Studios and Karoryfer Lecolds, baked by tools/kit015_samples.py and
// shrunk in kit 016 by tools/kit016_groove.py to 16 to 32 kHz mono in 8-bit block floating point) playing tempo-locked two-bar loops.
// Pattern mode: each key plays its own loop while held, locked to the song
// tempo and position like Shaker; bar two ends in a fill and the loop repeats
// for as long as the key is held. Seven styles of 24 loops each (the lower
// octave plays the groove with a one-beat fill, the upper octave a busier
// variation with a two-beat fill). One-shot mode: each key is one drum hit, with
// the closed and pedal hats choking the open hat. Every hit picks a velocity
// layer and round-robin and varies a little in level, tuning and time.
// Original code and patterns. MIT, copyright 2026 Open-XY contributors. The SDK
// headers this file includes are Open-XY, MIT, copyright the Open-XY
// contributors (etcetc000).
namespace groovekit {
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
u32 cents_ratio(i32 cents) {
    if (cents < -4800) cents = -4800;
    if (cents > 4800) cents = 4800;
    i32 octave = 0;
    while (cents < 0) { cents += 1200; --octave; }
    while (cents >= 1200) { cents -= 1200; ++octave; }
    const u32 r = (kSemitone[cents / 100] * (kCent[cents % 100] >> 4)) >> 12;
    return octave >= 0 ? r << octave : r >> -octave;
}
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
// Swing scale for the tempo: full at 85 to 90 BPM, a little more slower, less faster (Q10).
u32 tempo_feel(u32 bpm_x10) {
    if (bpm_x10 <= 750u) return 1100u;
    if (bpm_x10 <= 850u) return 1100u - (bpm_x10 - 750u) * 76u / 100u;
    if (bpm_x10 <= 900u) return 1024u;
    if (bpm_x10 <= 1200u) return 1024u - (bpm_x10 - 900u) * 164u / 300u;
    if (bpm_x10 <= 1600u) return 860u - (bpm_x10 - 1200u) * 160u / 400u;
    return 700u;
}
// Per-style kit voicing: tuning in cents (kick, snare, hats, toms) and a tone offset (of 1023).
struct Voicing { short kick, snare, hats, toms, tone; };
const Voicing kVoicing[7] = {
    {-100, -120, -50, -100, -90},  // hip hop: low, fat, a little dark
    {0, 0, 0, 0, 40},              // alt: as recorded, open
    {-60, -200, -100, -150, -140}, // R&B: deep, soft snare, warm
    {0, 50, 0, 0, 80},             // rock: bright and cracking
    {150, 220, 100, 200, 30},      // reggaeton: tight, high snare
    {60, 160, 120, 250, 50},       // latin: tuned up, crisp
    {0, 110, 60, 50, 60},          // funk: tight snare, crisp hats
};
// Mix level per sound (Q15) and the part bit (1 kick, 2 snare, 4 hats, 8 perc).
enum Sound : u32 { kKick, kSnare, kHat, kOpen, kPerc, kLowTom, kHighTom, kRim, kPedal, kShaker, kTamb, kSoft };
const unsigned short kLevel[12] = {16800, 21300, 15700, 13400, 17900, 17900, 17200, 18800, 14600, 14600, 13400, 18800};
const unsigned char kPart[12] = {1, 2, 4, 4, 8, 2, 2, 2, 4, 8, 8, 2};

// Pick the recording for a sound at a pattern velocity (45..255); returns the
// recording's nominal velocity so the gain makes up the difference.
u32 pick(u32 sound, u32 vel, u32& rr, u32& nominal) {
    ++rr;
    switch (sound) {
    case kKick:
        if (vel >= 180u) { nominal = 255; return rr & 1u ? k_kick_v4_r1 : k_kick_v4_r2; }
        nominal = 170; return rr & 1u ? k_kick_v3_r1 : k_kick_v3_r3;
    case kSnare:
        if (vel >= 230u) { nominal = 255; return k_snare_v36; }
        if (vel >= 170u) { nominal = 205; return k_snare_v28; }
        if (vel >= 115u) { nominal = 150; return k_snare_v22; }
        if (vel >= 60u) { nominal = 90; return k_snare_v10; }
        nominal = 55; return k_snare_v4;
    case kSoft: nominal = 120; return k_snare_v10;
    case kHat: {
        static const u32 loud[2] = {k_chat_v4_r1, k_chat_v4_r2}, mid[2] = {k_chat_v3_r1, k_chat_v3_r2};
        if (vel >= 220u) { nominal = 255; return loud[rr & 1u]; }
        if (vel >= 120u) { nominal = 180; return mid[rr & 1u]; }
        nominal = 110; return k_chat_v2_r1;
    }
    case kOpen: nominal = 200; return k_ohat;
    case kPedal: nominal = 200; return k_phat;
    case kPerc:
        if (vel >= 150u) { nominal = 230; return k_xstick_v14; }
        nominal = 150; return k_xstick_v9;
    case kLowTom: nominal = 230; return k_ltom;
    case kHighTom: nominal = 230; return k_htom;
    case kRim: nominal = 255; return k_rimshot;
    case kShaker: nominal = 200; return rr & 1u ? k_shaker_r1 : k_shaker_r4;
    default: nominal = 200; return rr & 1u ? k_tamb_r1 : k_tamb_r3;
    }
}

// Start a hit: velocity 0..255, extra cents, human 0..1023.
void strike(Voice& v, Shared& sh, u32 sound, u32 vel, i32 cents, u32 human) {
    u32 nominal = 255;
    const u32 id = pick(sound, vel, v.rr, nominal);
    const Sample& s = kSamples[id];
    // Level: the velocity against the recording's own, up to 1.25x, plus human variation (up to 18 percent).
    i32 gain = i32(kLevel[sound]) * i32(vel) / i32(nominal);
    if (gain > i32(kLevel[sound]) * 5 / 4) gain = i32(kLevel[sound]) * 5 / 4;
    gain += (gain >> 10) * ((dice(v.noise) * i32(human) * 3 >> 14) >> 4);
    if (gain < 0) gain = 0;
    if (gain > 32767) gain = 32767;
    cents += dice(v.noise) * i32(human) / 16384 * 22 / 1023;  // up to +-22 cents
    // Choke: a closed or pedal hat closes any open hat.
    const bool closes = sound == kHat || sound == kPedal;
    if (closes) {
        ++sh.closed_hats;
        for (u32 i = 0; i < kSlots; ++i)
            if (v.slots[i].group == 1u && v.slots[i].gain && !v.slots[i].fade) v.slots[i].fade = v.slots[i].gain / 96 + 1;
        v.choke_seen = sh.closed_hats;
    }
    // Take a free slot, else the quietest, fading out the one stolen.
    u32 best = v.next_slot, quiet = 0x7fffffff;
    for (u32 i = 0; i < kSlots; ++i) {
        const u32 j = (v.next_slot + i) % kSlots;
        if (!v.slots[j].gain) { best = j; break; }
        if (u32(v.slots[j].gain) < quiet) { quiet = u32(v.slots[j].gain); best = j; }
    }
    v.next_slot = (best + 1u) % kSlots;
    Slot& o = v.slots[best];
    o.pos = 0;
    // 32000 / 44100 in Q16, retuned, then scaled to the hit's own rate (16, 24 or 32 kHz).
    o.step = (((47554u * (cents_ratio(cents) >> 4)) >> 12) * s.rate_q8) >> 8;
    o.end = (s.length - 1u) << 16;
    o.offset = s.offset;
    o.gain = gain;
    o.fade = 0;
    o.group = sound == kOpen ? 1u : 0u;
    o.age = 0;
    v.live = 1;
    ++v.hits;
}

// Pattern event to sound, per style: latin hats play the shaker, rock perc the pedal hat.
u32 sound_of(u32 inst, u32 style) {
    switch (inst) {
    case 0: return kKick;
    case 1: return kSnare;
    case 2: return style == 5u ? kShaker : kHat;
    case 3: return kOpen;
    case 4: return style == 3u ? kPedal : kPerc;
    case 5: return kLowTom;
    case 6: return kHighTom;
    default: return kRim;
    }
}
i32 tune_of(u32 sound, u32 style) {
    if (style > 6u) return 0;
    const Voicing& k = kVoicing[style];
    switch (sound) {
    case kKick: return k.kick;
    case kSnare: case kRim: case kPerc: case kSoft: return k.snare;
    case kHat: case kOpen: case kPedal: return k.hats;
    case kLowTom: case kHighTom: return k.toms;
    default: return 0;
    }
}
const unsigned char kPartsMask[8] = {15, 11, 14, 7, 3, 13, 12, 1};
// One-shot key map by note name, lower octave then upper (odd) octave:
// sound, velocity scale and cents.
struct Pad { unsigned char sound, vel; short cents; };
const Pad kPads[24] = {
    {kKick, 230, 0}, {kPerc, 220, 0}, {kSnare, 240, 0}, {kSnare, 85, 0}, {kRim, 255, 0}, {kLowTom, 220, 0},
    {kHat, 200, 0}, {kHighTom, 220, 0}, {kPedal, 200, 0}, {kTamb, 210, 0}, {kOpen, 210, 0}, {kShaker, 210, 0},
    {kKick, 160, 0}, {kPerc, 130, 0}, {kSoft, 120, -150}, {kSnare, 62, 0}, {kSnare, 180, 0}, {kLowTom, 150, -300},
    {kHat, 120, 0}, {kHighTom, 150, 200}, {kHat, 255, 0}, {kTamb, 140, 0}, {kOpen, 140, 0}, {kShaker, 140, 0},
};

// A pattern hit's time in Q16 ticks from its cycle start: the style's swing on
// off 16ths scaled by Feel, its per-part lag (ms) and human drift.
i32 hit_time(const Voice& v, const Event& e, u32 feel10, u32 human10, u32& seed) {
    i32 t = i32(e.tick) << 16;
    const u32 tick = e.tick % 48u;
    if (tick == 24u) {
        const u32 base = u32(kSwing[v.style]) * 10u;  // of 1000, a full triplet
        u32 amount = feel10 < 512u ? base * feel10 >> 9 : base + ((1000u - base) * (feel10 - 512u) >> 9);
        amount = amount * tempo_feel(v.bpm_x10) >> 10;
        if (amount > 1000u) amount = 1000u;
        t += i32((8u << 16) / 1000u * amount);  // a full triplet moves the off 16th by 8 ticks
    }
    static const unsigned char kPartIndex[8] = {0, 1, 2, 2, 3, 1, 1, 1};
    i32 ms16 = i32(kLag[v.style][kPartIndex[e.inst]]) * 16;
    // Human drift: up to 6 ms (9 on ghosts) at full Human.
    ms16 += dice(seed) * i32(human10) / 16384 * (e.vel < 100 ? 144 : 96) / 1023;
    t += (ms16 * 2822 >> 10) * i32(v.advance >> 6) >> 6;
    return t;
}
u32 seek(const Loop& g, i32 position, i32 grace) {
    u32 i = 0;
    while (i < g.count && (i32(kEvents[g.first + i].tick) << 16) < position - grace) ++i;
    return i;
}
void pattern_strike(Voice& v, Shared& sh, const Event& e, opxy::Parameters p) {
    const u32 sound = sound_of(e.inst, v.style);
    if (!(kPartsMask[enum_step(p, 1, 8)] & kPart[sound])) return;
    const u32 human = slot10(p, 3);
    i32 vel = i32(e.vel) + (dice(v.noise) * i32(human) / 16384 * 30 / 1023);
    vel = vel < 30 ? 30 : vel > 255 ? 255 : vel;
    strike(v, sh, sound, u32(vel), tune_of(sound, v.style), human);
}

// Mix the slots and run the bus over [from, to): tone, grit, room and the limiter.
void play(Voice& v, opxy::Output out, u32 from, u32 to, opxy::Parameters p) {
    if (!v.live) {
        for (u32 i = from; i < to; ++i) out[i] = 0;
        return;
    }
    const u32 grit10 = slot10(p, 6), room10 = slot10(p, 7);
    const i32 drive = 1024 + i32(grit10 * 5u);           // Q10, 1x to 6x into the clip
    const i32 makeup = 1024 - i32(grit10 * 11u / 20u);   // Q10, 1 to 0.45
    const i32 wet = i32(room10) * 22;                     // Q15, up to about 0.69
    const i32 g = v.tone_g, boost = v.tone_boost;
    i32 low = v.tone_low, la = v.room_lpa, lb = v.room_lpb;
    u32 ri = v.room_i, rj = v.room_j;
    for (u32 i = from; i < to; ++i) {
        i32 x = 0;
        for (u32 k = 0; k < kSlots; ++k) {
            Slot& s = v.slots[k];
            if (!s.gain) continue;
            const u32 at = s.offset + (s.pos >> 16);
            const i32 a = i32(kMant[at]) << kShift[at >> 4], b = i32(kMant[at + 1]) << kShift[(at + 1) >> 4];
            const i32 smp = a + (((b - a) * i32((s.pos >> 1) & 0x7fffu)) >> 15);
            x += (smp * s.gain) >> 3;  // Q27 at full scale and gain
            s.pos += s.step;
            if (s.fade) { s.gain -= s.fade; if (s.gain < 0) s.gain = 0; }
            if (s.pos >= s.end) s.gain = 0;
        }
        // Tone: one-pole lowpass below the middle, a lift of the highs above.
        low += multiply(x - low, g);
        i32 y = boost ? x + ((x - low) >> 10) * boost : low;
        // Room: two damped feedback combs (25 and 34 ms), stored at 16 bits.
        if (wet) {
            const i32 ca = i32(v.comb_a[ri]) << 12, cb = i32(v.comb_b[rj]) << 12;
            la += (ca - la) >> 2;
            lb += (cb - lb) >> 2;
            i32 fa = (y >> 1) + (la >> 1) + (la >> 3);  // feedback 0.625
            i32 fb = (y >> 1) + (lb >> 1) + (lb >> 4);  // 0.5625
            fa >>= 12; fb >>= 12;
            v.comb_a[ri] = opxy::i16(fa > 32767 ? 32767 : fa < -32768 ? -32768 : fa);
            v.comb_b[rj] = opxy::i16(fb > 32767 ? 32767 : fb < -32768 ? -32768 : fb);
            if (++ri >= kCombA) ri = 0;
            if (++rj >= kCombB) rj = 0;
            y += ((la + lb) >> 15) * wet;
        }
        // Grit and the limiter: drive into a cubic soft clip (u - u^3 / 3 up to
        // 0.75 full scale), then make up so more Grit is dirtier, not louder.
        // A full single hit enters at half scale; the output never reaches half scale.
        y = y > 536870911 ? 536870911 : y < -536870911 ? -536870911 : y;
        i32 d = (y >> 12) * drive;
        d = d > 50331647 ? 50331647 : d < -50331647 ? -50331647 : d;
        d <<= 5;
        i32 c = d - multiply(multiply(d, d), d) / 3;  // at most 0.61 of full scale
        c = (c >> 10) * makeup;
        // Kit 019: x 1.156 (under 0.71 of full scale), then 7 dB of make-up
        // into the soft ceiling (-1 dBFS) so loops sit near stock loudness.
        out[i] = loud::out(c + (c >> 3) + (c >> 5), kLoud_groovekit);
    }
    v.tone_low = low; v.room_lpa = la; v.room_lpb = lb; v.room_i = ri; v.room_j = rj;
}

// Per block: punch shaping, choke from other voices, the tone filter, retire silence.
void block_update(Voice& v, Shared& sh, opxy::Parameters p, u32 style) {
    const u32 punch10 = slot10(p, 5);
    // Punch: the first 3 ms up to 1.5x, then tails shortened (full: -60 dB in about 0.12 s).
    const i32 tail = 32768 - i32(punch10 * 9u / 4u);
    bool any = false;
    for (u32 k = 0; k < kSlots; ++k) {
        Slot& s = v.slots[k];
        if (!s.gain) continue;
        any = true;
        if (s.age == 0) s.gain += i32((u32(s.gain) * punch10) >> 11);
        else if (s.age == 2) s.gain -= i32((u32(s.gain) * punch10) >> 12);
        else if (s.age > 4 && punch10) s.gain = (s.gain * tail) >> 15;
        if (s.gain > 32767) s.gain = 32767;
        ++s.age;
    }
    if (sh.closed_hats != v.choke_seen) {
        v.choke_seen = sh.closed_hats;
        for (u32 k = 0; k < kSlots; ++k)
            if (v.slots[k].group == 1u && v.slots[k].gain && !v.slots[k].fade) v.slots[k].fade = v.slots[k].gain / 96 + 1;
    }
    i32 t10 = i32(slot10(p, 4)) + (style < 7u ? kVoicing[style].tone : kVoicing[style - 7u].tone);
    t10 = t10 < 0 ? 0 : t10 > 1023 ? 1023 : t10;
    if (t10 >= 512) {
        v.tone_g = kSvf[600] >> 1;
        v.tone_boost = (t10 - 512) * 2;  // Q10 lift, up to about 1x more highs
    } else {
        const u32 hz = 1500u + u32(t10 * t10) * 66u / 1000u;  // 1.5 kHz to about 18.8 kHz
        u32 idx = (hz * 6087u) >> 16;
        v.tone_g = idx >= 1024u ? 2147483647 : kSvf[idx] >> 1;
        v.tone_boost = 0;
    }
    // Live while a slot plays or the room still rings (about 0.5 s after the last hit).
    if (any) v.live = 400; else if (v.live) --v.live;
}
}

inline void initialize(Voice& voice, Shared&, opxy::u32 owner) {
    voice.noise = 0x9e3779b9u ^ (owner * 2654435761u);
    if (!voice.noise) voice.noise = 1;
    voice.started = 0;
    voice.live = 0;
}

inline void start(Voice& voice, Shared& shared, opxy::u32) {
    voice.started = 0;
    voice.hits = 0;
    voice.choke_seen = shared.closed_hats;
}

inline void destroy(Voice&, Shared&, opxy::u32) {}

inline void render(Voice& voice, Shared& shared, opxy::u32, opxy::Output output, opxy::Parameters parameters,
                   opxy::Pitch pitch, const opxy::Transport& transport) {
    u32 bpm = transport.bpm_x10;
    if (bpm < 200u || bpm > 3000u) bpm = 1200u;
    if (bpm != voice.bpm_x10) { voice.bpm_x10 = bpm; voice.advance = block_advance(bpm); }
    const u32 feel10 = slot10(parameters, 2), human10 = slot10(parameters, 3);
    const u32 style = enum_step(parameters, 0, 14);
    if (!voice.started) {
        u32 name; i32 octave;
        note_of(pitch[0], name, octave);
        voice.key = name + ((octave & 1) ? 12u : 0u);
        voice.started = 1;
        voice.oneshot = style >= 7u;
        voice.style = style % 7u;
        voice.loop = voice.style * kKeys + voice.key;
        if (voice.oneshot) {
            const Pad& pad = kPads[voice.key];
            strike(voice, shared, pad.sound, pad.vel, pad.cents + tune_of(pad.sound, voice.style), human10 >> 1);
        } else {
            voice.clock_ticks = transport.playing ? transport.ticks96 : 0u;
            voice.clock_frac = 0;
            voice.cycle_base = voice.clock_ticks - voice.clock_ticks % kLoopTicks;
            const Loop& g = kLoops[voice.loop];
            const i32 into = i32(voice.clock_ticks - voice.cycle_base) << 16;
            voice.event = seek(g, into, 6 << 16);
            voice.next_cycle = 0;
            if (voice.event >= g.count) { voice.event = 0; voice.next_cycle = i32(kLoopTicks) << 16; }
            voice.next_time = voice.next_cycle + hit_time(voice, kEvents[g.first + voice.event], feel10, human10, voice.noise);
            if (voice.next_time < into) voice.next_time = into;
        }
    } else if (!voice.oneshot && transport.playing) {
        const i32 drift = i32(transport.ticks96 - voice.clock_ticks);
        if (drift > 1 || drift < -1) {
            const Loop& g = kLoops[voice.loop];
            voice.clock_ticks = transport.ticks96;
            voice.clock_frac = 0;
            voice.cycle_base = voice.clock_ticks - voice.clock_ticks % kLoopTicks;
            const i32 into = i32(voice.clock_ticks - voice.cycle_base) << 16;
            voice.event = seek(g, into, 0);
            voice.next_cycle = 0;
            if (voice.event >= g.count) { voice.event = 0; voice.next_cycle = i32(kLoopTicks) << 16; }
            voice.next_time = voice.next_cycle + hit_time(voice, kEvents[g.first + voice.event], feel10, human10, voice.noise);
        }
    }
    block_update(voice, shared, parameters, voice.oneshot ? voice.style + 7u : voice.style);
    if (voice.oneshot) { play(voice, output, 0, 64, parameters); return; }
    const Loop& g = kLoops[voice.loop];
    i32 position = (i32(voice.clock_ticks - voice.cycle_base) << 16) + i32(voice.clock_frac);
    const i32 end = position + i32(voice.advance);
    u32 done = 0;
    for (unsigned guard = 0; guard < 24; ++guard) {
        if (voice.next_time >= end) break;
        u32 at = 0;
        if (voice.next_time > position) at = (u32(voice.next_time - position) * 64u) / voice.advance;
        if (at > 63u) at = 63u;
        if (at < done) at = done;
        play(voice, output, done, at, parameters);
        done = at;
        pattern_strike(voice, shared, kEvents[g.first + voice.event], parameters);
        ++voice.event;
        if (voice.event >= g.count) { voice.event = 0; voice.next_cycle += i32(kLoopTicks) << 16; }
        voice.next_time = voice.next_cycle + hit_time(voice, kEvents[g.first + voice.event], feel10, human10, voice.noise);
    }
    play(voice, output, done, 64, parameters);
    u32 frac = voice.clock_frac + voice.advance;
    voice.clock_ticks += frac >> 16;
    voice.clock_frac = frac & 65535u;
    while (voice.clock_ticks - voice.cycle_base >= kLoopTicks) {
        voice.cycle_base += kLoopTicks;
        voice.next_time -= i32(kLoopTicks) << 16;
        voice.next_cycle -= i32(kLoopTicks) << 16;
    }
}
}
