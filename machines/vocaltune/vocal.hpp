#pragma once
// Original Vocal Tune DSP for the Open-XY SDK (MIT).
// Pitch tracking is an original fixed-point YIN cumulative-mean search
// (the method is de Cheveigne and Kawahara, 2002). One pass stores a pitch
// word per 256-frame hop: period, voiced flag, and confidence. That pass
// does not render audio and does not depend on key, scale, amount, or
// formant. Playback is an original pitch-synchronous overlap-add: grains
// keep the sung timing, the hop sets the corrected pitch, and a separate
// read rate moves formants. Key, scale, feel, and formant are read again
// every block. A short glide, a held scale tone, and a continuous output
// grid keep a note change from clicking. Reverse walks the same marks
// backward and reads each grain backward. Backing voices, when the pad asks
// for them, reuse this playhead and these marks. Each voice has its own hop
// and grains. Count 0 leaves the lead loop alone.
#include <opxy/sample.hpp>
#include <opxy/sample_analysis.hpp>
#include "tables.hpp"

namespace vocaltune {
const opxy::u32 kMagic = 0x56544e31u;
const opxy::u32 kHeader = 8;
const opxy::u32 kHop = 256;
const opxy::u32 kMaxFrames = 882000; // 20 seconds at 44.1 kHz, the stock loader cap
const opxy::u32 kDecim = 2;
const opxy::u32 kMinLag = 20;
const opxy::u32 kMaxLag = 300;
const opxy::u32 kWindow = 240;
const opxy::u32 kKeyCount = 12;
const opxy::u32 kScaleCount = 8;
const opxy::i32 kPeak = 1073741824; // half scale

// Scale tones as bits, root at bit 0. major, natural minor, harmonic minor,
// major pentatonic, dorian, mixolydian, chromatic, whole tone.
static const opxy::u16 kScaleMask[8] = {
    2741, 1453, 2477, 661, 1709, 1717, 4095, 1365
};

struct Acc { opxy::u32 lo, hi; };

struct Params {
    opxy::u32 key;
    opxy::u32 scale;
    opxy::u32 amount_q15;
    opxy::i32 formant_cents;
    opxy::u32 mix_q15;
    opxy::i32 trans_cents;
    opxy::i32 range_cents;
    opxy::u32 level_q15;
    opxy::u32 voices; // 0, 1 octave, or 2 (diatonic 3rd and 5th)
    opxy::u32 loop;   // 1 wraps at the trim edge, 0 plays once
};

struct Grain {
    opxy::u32 src_frame;
    opxy::u32 out_q8;
    opxy::u32 half;
    opxy::u32 alive;
};

// One backing voice. Grains sit on the lead's output clock. `next_q8` is 0
// until the first grain, then the output position of the next one.
struct Harm {
    Grain grains[4];
    opxy::u32 next_q8;
    opxy::u32 gain_q15;
    opxy::u32 hop_q8;
    // Source Q8 advanced per output sample. Pitch sets this from the analysis
    // period and the synthesis hop, then formant scales it like the lead.
    opxy::u32 rate_q8;
};

struct Engine {
    // Integer source frame plus a Q16 fraction. One Q16 position wraps a
    // 32-bit word after 65536 frames at 44.1 kHz (1.486 seconds).
    opxy::u32 frame;
    opxy::u32 frac_q16;
    opxy::u32 begin;
    opxy::u32 end;
    opxy::u32 reverse;
    opxy::u32 finished;
    opxy::i32 smooth_q8; // output pitch, midi cents in Q8
    opxy::u32 smooth_ready;
    opxy::u32 out_q8;
    opxy::u32 next_grain_q8;
    opxy::u32 voiced_mix;
    opxy::u32 last_mark;
    opxy::u32 grain_half;
    opxy::u32 origin;       // source frame where this direction started
    opxy::u32 held_pc;      // scale degree 0..11, or 0xffffffff when none
    opxy::i32 target_cents; // midi cents the glide is chasing
    Grain grains[4];
    opxy::u32 lead_hop_q8;
    opxy::u32 lead_half;
    opxy::u32 lead_mark;
    Harm harm[2];
    opxy::u32 ramp_q15;     // fade-in after a start or a loop seam
    // Kit 021: the formant ratio the lead and backing grains use now (Q12).
    // It eases toward the pad's formant one grain at a time and relaxes
    // toward neutral on a voiced onset or a fast pitch move, so formant -3
    // no longer doubles the lead there.
    opxy::u32 fq_cur;
    opxy::u32 prev_src_out; // last lead grain's source period in output samples
    // Kit 021 freeze: output index into the frozen render, and the source
    // (0 live, 1 frozen) the last block played from.
    opxy::u32 frz_m;
    opxy::u32 frz_mode;
};
static_assert(sizeof(Engine) == 320, "Voice size follows the engine layout");


static opxy::u32 log2_q16(opxy::u32 x) {
    if (x <= 1) return 0;
    opxy::u32 bits = 0;
    opxy::u32 t = x;
    if (t >= 65536u) { t >>= 16; bits += 16; }
    if (t >= 256u) { t >>= 8; bits += 8; }
    if (t >= 16u) { t >>= 4; bits += 4; }
    if (t >= 4u) { t >>= 2; bits += 2; }
    if (t >= 2u) { bits += 1; }
    opxy::u32 mant = bits >= 10 ? (x >> (bits - 10)) & 1023u : (x << (10 - bits)) & 1023u;
    return (bits << 16) + kLogMantissa[mant];
}

static opxy::i32 period_to_midi_cents(opxy::u32 period_q8, opxy::u32 rate) {
    if (period_q8 < 2 || rate < 2) return 6900;
    // freq = rate * 256 / period_q8. MIDI cents use A4 = 6900.
    opxy::i32 num = opxy::i32(log2_q16(rate)) + (8 << 16);
    opxy::i32 den = opxy::i32(log2_q16(period_q8)) + opxy::i32(log2_q16(440));
    return 6900 + ((num - den) * 1200) / 65536;
}

static opxy::i32 wrap1200(opxy::i32 v) {
    opxy::i32 m = v % 1200;
    return m < 0 ? m + 1200 : m;
}

// Signed cents to add so midi_cents lands on the nearest scale tone, or 0
// when that tone is farther than range_cents.
static opxy::i32 snap_cents(opxy::i32 midi_cents, opxy::u32 key, opxy::u32 scale, opxy::i32 range_cents) {
    if (scale >= kScaleCount) scale = 0;
    if (key >= kKeyCount) key = 0;
    if (range_cents < 0) range_cents = 0;
    opxy::u16 mask = kScaleMask[scale];
    opxy::i32 from_key = wrap1200(wrap1200(midi_cents) - opxy::i32(key) * 100);
    opxy::i32 best = 0;
    opxy::i32 best_abs = 1200;
    for (opxy::u32 d = 0; d < 12; ++d) {
        if (((mask >> d) & 1u) == 0) continue;
        opxy::i32 dist = opxy::i32(d) * 100 - from_key;
        if (dist > 600) dist -= 1200;
        if (dist < -600) dist += 1200;
        opxy::i32 ad = dist < 0 ? -dist : dist;
        if (ad < best_abs) { best_abs = ad; best = dist; }
    }
    return best_abs > range_cents ? 0 : best;
}

// Open, Subtle, Medium, Hard. amount_q15 is the pad step times 32767/15.
// Subtle corrects part of the way. Medium and Hard land on the tone.
// The time constants are the glide (about 40 ms, 14 ms, and 4 ms).
struct Feel {
    opxy::u32 blend_q15;
    opxy::u32 tau;
    opxy::i32 hyst;
};

static Feel feel_for(opxy::u32 amount_q15) {
    Feel f;
    if (amount_q15 < 16000u) {
        f.blend_q15 = 13107u;
        f.tau = 1764u;
        f.hyst = 40;
        return f;
    }
    if (amount_q15 < 24000u) {
        f.blend_q15 = 32767u;
        f.tau = 617u;
        f.hyst = 22;
        return f;
    }
    f.blend_q15 = 32767u;
    f.tau = 176u;
    f.hyst = 14;
    return f;
}

// Signed cents to the chosen scale tone. `held` stays on its degree until
// another tone is closer by more than `hyst`, so a note on a boundary
// does not flutter. A degree that left the scale is dropped at once.
static opxy::i32 choose_correction(opxy::i32 midi_cents, opxy::u32 key, opxy::u32 scale,
                                   opxy::i32 range_cents, opxy::u32& held, opxy::i32 hyst) {
    if (scale >= kScaleCount) scale = 0;
    if (key >= kKeyCount) key = 0;
    if (range_cents < 0) range_cents = 0;
    if (hyst < 0) hyst = 0;
    opxy::u16 mask = kScaleMask[scale];
    opxy::i32 from_key = wrap1200(wrap1200(midi_cents) - opxy::i32(key) * 100);
    opxy::i32 best = 0;
    opxy::i32 best_abs = 1200;
    opxy::u32 best_d = 0;
    for (opxy::u32 d = 0; d < 12; ++d) {
        if (((mask >> d) & 1u) == 0) continue;
        opxy::i32 dist = opxy::i32(d) * 100 - from_key;
        if (dist > 600) dist -= 1200;
        if (dist < -600) dist += 1200;
        opxy::i32 ad = dist < 0 ? -dist : dist;
        if (ad < best_abs) { best_abs = ad; best = dist; best_d = d; }
    }
    opxy::u32 use_d = best_d;
    opxy::i32 use = best;
    opxy::i32 use_abs = best_abs;
    if (held < 12u && ((mask >> held) & 1u)) {
        opxy::i32 dist = opxy::i32(held) * 100 - from_key;
        if (dist > 600) dist -= 1200;
        if (dist < -600) dist += 1200;
        opxy::i32 ad = dist < 0 ? -dist : dist;
        if (ad <= range_cents && ad <= best_abs + hyst) {
            use_d = held;
            use = dist;
            use_abs = ad;
        }
    }
    if (use_abs > range_cents) {
        held = 0xffffffffu;
        return 0;
    }
    held = use_d;
    return use;
}

static void retarget(Engine& e, const Params& params, opxy::i32 source_cents, opxy::i32 transpose) {
    // held_pc packs the degree in the low byte and the key and scale above it.
    // A new key or scale drops the held degree so the new tone is chosen now.
    opxy::u32 degree = e.held_pc & 0xffu;
    opxy::u32 prev_key = (e.held_pc >> 8) & 0xffu;
    opxy::u32 prev_scale = (e.held_pc >> 16) & 0xffu;
    opxy::u32 held = degree;
    if (prev_key != params.key || prev_scale != params.scale || degree > 11u) held = 0xffffffffu;
    Feel feel = feel_for(params.amount_q15);
    opxy::i32 corr = choose_correction(source_cents, params.key, params.scale, params.range_cents,
                                       held, feel.hyst);
    // No scale tone in range: the plain nearest-tone search agrees, and it
    // keeps that search live for every translation unit that renders.
    if (held > 11u)
        corr = snap_cents(source_cents, params.key, params.scale, params.range_cents);
    corr = (corr * opxy::i32(feel.blend_q15)) >> 15;
    e.target_cents = source_cents + transpose + corr;
    opxy::u32 stored = held > 11u ? 0xffu : held;
    e.held_pc = stored | ((params.key & 0xffu) << 8) | ((params.scale & 0xffu) << 16);
}

// Move the output pitch toward `target_cents`. The first call lands on it.
// Later calls step a Q8 fraction so a slow feel does not jump a whole cent
// every sample, and a hard feel still settles in a few milliseconds.
// Glide coefficient for a feel's time constant. Kit 008: computed once per
// block, not once per sample, since the feel only changes between blocks.
static opxy::i32 glide_alpha(opxy::u32 tau) {
    if (tau < 64u) tau = 64u;
    opxy::i32 alpha = opxy::i32(32767u / tau);
    return alpha < 1 ? 1 : alpha;
}

static void glide_toward(Engine& e, opxy::i32 target_cents, opxy::i32 alpha) {
    opxy::i32 target_q8 = target_cents << 8;
    if (!e.smooth_ready) {
        e.smooth_q8 = target_q8;
        e.smooth_ready = 1;
        return;
    }
    opxy::i32 delta = target_q8 - e.smooth_q8;
    opxy::i32 step = (delta * alpha) >> 15;
    if (step == 0 && delta != 0) step = delta > 0 ? 1 : -1;
    e.smooth_q8 += step;
}

static opxy::u32 exp_ratio_q12(opxy::u32 frac_cents) {
    if (frac_cents >= 1200) return 8192;
    opxy::u32 idx = frac_cents * 1024u / 1200u;
    if (idx > 1023) idx = 1023;
    return kExpOctave[idx];
}

// period_q8 * 2^(-delta_cents/1200), clamped to a vocal hop range.
static opxy::u32 scale_period_q8(opxy::u32 period_q8, opxy::i32 delta_cents) {
    if (delta_cents > 4800) delta_cents = 4800;
    if (delta_cents < -4800) delta_cents = -4800;
    opxy::u32 mag = delta_cents >= 0 ? opxy::u32(delta_cents) : opxy::u32(-delta_cents);
    opxy::u32 oct = mag / 1200u;
    opxy::u32 ratio = exp_ratio_q12(mag % 1200u);
    opxy::u32 scaled;
    if (delta_cents >= 0) {
        opxy::u32 wide = period_q8 > (0xffffffffu >> 12) ? (0xffffffffu >> 12) : period_q8;
        scaled = ratio ? (wide << 12) / ratio : wide;
        scaled = oct >= 16 ? (24u << 8) : scaled >> oct;
    } else {
        scaled = (period_q8 >> 12) * ratio + ((period_q8 & 4095u) * ratio >> 12);
        if (oct >= 8 || scaled > (1600u << 8) >> (oct > 8 ? 8 : oct)) scaled = 1600u << 8;
        else scaled <<= oct;
    }
    if (scaled < (24u << 8)) scaled = 24u << 8;
    if (scaled > (1600u << 8)) scaled = 1600u << 8;
    return scaled;
}

static opxy::i32 read_mono(const opxy::i16* data, opxy::u32 frames, opxy::u32 channels, opxy::u32 frame) {
    if (!data || frame >= frames) return 0;
    opxy::u32 ch = channels < 1 ? 1u : channels;
    const opxy::i16* s = data + frame * ch;
    opxy::i32 a = s[0];
    if (ch == 1) return a;
    return (a + opxy::i32(s[1])) / 2;
}

static opxy::i32 read_decim(const opxy::i16* data, opxy::u32 frames, opxy::u32 channels, opxy::u32 index) {
    opxy::u32 f = index * kDecim;
    opxy::i32 a = read_mono(data, frames, channels, f);
    opxy::i32 b = read_mono(data, frames, channels, f + 1);
    return (a + b) / 2;
}

static inline __attribute__((always_inline)) opxy::i32 read_linear(const opxy::i16* data, opxy::u32 frames,
                                                                   opxy::u32 channels, opxy::i32 pos_q8) {
    if (pos_q8 < 0) return 0;
    opxy::u32 idx = opxy::u32(pos_q8) >> 8;
    opxy::u32 frac = opxy::u32(pos_q8) & 255u;
    if (idx >= frames) return 0;
    // Kit 008: inline mono fast path, the same arithmetic as read_mono.
    if (channels <= 1 && data) {
        opxy::i32 a = data[idx];
        opxy::i32 b = idx + 1 < frames ? opxy::i32(data[idx + 1]) : a;
        return a + ((b - a) * opxy::i32(frac) >> 8);
    }
    opxy::i32 a = read_mono(data, frames, channels, idx);
    opxy::i32 b = idx + 1 < frames ? read_mono(data, frames, channels, idx + 1) : a;
    return a + ((b - a) * opxy::i32(frac) >> 8);
}

static opxy::u32 square_shift10(opxy::u32 ad) {
    opxy::u32 hi = ad >> 8;
    opxy::u32 lo = ad & 255u;
    return hi * hi * 64u + ((hi * lo) >> 1) + ((lo * lo) >> 10);
}

static Acc acc_add(Acc a, opxy::u32 b) {
    opxy::u32 s = a.lo + b;
    a.hi += (s < a.lo);
    a.lo = s;
    return a;
}

static Acc mul32(opxy::u32 a, opxy::u32 b) {
    opxy::u32 a0 = a & 65535u, a1 = a >> 16;
    opxy::u32 b0 = b & 65535u, b1 = b >> 16;
    opxy::u32 p0 = a0 * b0;
    opxy::u32 p1 = a0 * b1;
    opxy::u32 p2 = a1 * b0;
    opxy::u32 p3 = a1 * b1;
    Acc r;
    r.lo = p0;
    r.hi = p3;
    opxy::u32 mid = p1 + p2;
    r.hi += (mid < p1);
    opxy::u32 lo_add = mid << 16;
    opxy::u32 new_lo = r.lo + lo_add;
    r.hi += (mid >> 16) + (new_lo < r.lo);
    r.lo = new_lo;
    return r;
}

static opxy::u32 ratio_q15(Acc num, Acc den) {
    if ((den.hi | den.lo) == 0) return 32767;
    while (den.hi) {
        den.lo = (den.lo >> 1) | ((den.hi & 1u) << 31);
        den.hi >>= 1;
        num.lo = (num.lo >> 1) | ((num.hi & 1u) << 31);
        num.hi >>= 1;
    }
    while (den.lo > 65535u) {
        den.lo >>= 1;
        num.lo = (num.lo >> 1) | ((num.hi & 1u) << 31);
        num.hi >>= 1;
    }
    if (den.lo == 0) return 32767;
    if (num.hi || num.lo >= (den.lo << 1)) return 32767;
    return (num.lo << 15) / den.lo;
}

static opxy::u32 pack_pitch(opxy::u32 period_q8, opxy::u32 cmnd_q15, bool voiced) {
    if (!voiced || period_q8 < (24u << 8) || period_q8 > 0xfffffu) return 0;
    opxy::u32 cm = cmnd_q15 >> 5;
    if (cm > 1023u) cm = 1023u;
    return (period_q8 & 0xfffffu) | (1u << 20) | (cm << 21);
}

static void unpack_pitch(opxy::u32 word, opxy::u32& period_q8, bool& voiced) {
    voiced = (word & (1u << 20)) != 0;
    period_q8 = word & 0xfffffu;
}

// One YIN hop. The decimated span is copied once, then the cumulative mean
// stops at the first valley under the voicing threshold. That is the same
// lag a full scan would keep, and a voiced hop does less arithmetic.
static opxy::u32 analyze_hop(const opxy::SampleView& sample, opxy::u32 analyzed, opxy::u32 index) {
    opxy::u32 dec_frames = analyzed / kDecim;
    opxy::u32 dec_hop = kHop / kDecim;
    opxy::u32 dec_center = index * dec_hop + dec_hop / 2;
    if (dec_frames < kWindow + kMaxLag + 8 || dec_center >= dec_frames) return 0;
    opxy::u32 base = dec_center > kWindow / 2 ? dec_center - kWindow / 2 : 0;
    if (base + kWindow + kMaxLag >= dec_frames) return 0;

    opxy::i16 decim[kWindow + kMaxLag];
    opxy::u16 cmnd[kMaxLag + 1];
    opxy::u32 energy = 0;
    for (opxy::u32 j = 0; j < kWindow + kMaxLag; ++j) {
        opxy::i32 s = read_decim(sample.data, sample.frames, sample.channels, base + j);
        decim[j] = opxy::i16(s);
        if (j < kWindow) energy += opxy::u32(s < 0 ? -s : s);
    }
    cmnd[0] = 32767;
    Acc run = {0, 0};
    const opxy::u32 threshold = 5898; // about 0.18
    opxy::i32 tau = -1;
    for (opxy::u32 t = 1; t <= kMaxLag; ++t) {
        opxy::u32 sum = 0;
        for (opxy::u32 j = 0; j < kWindow; ++j) {
            opxy::i32 d = opxy::i32(decim[j]) - opxy::i32(decim[j + t]);
            sum += square_shift10(d < 0 ? opxy::u32(-d) : opxy::u32(d));
        }
        run = acc_add(run, sum);
        cmnd[t] = opxy::u16(ratio_q15(mul32(sum, t), run));
        if (tau < 0) {
            if (t >= kMinLag && cmnd[t] < threshold) tau = opxy::i32(t);
        } else if (cmnd[t] < cmnd[t - 1]) {
            tau = opxy::i32(t);
        } else {
            break;
        }
    }
    if (tau < 0) return 0;
    opxy::i32 s0 = tau > 0 ? opxy::i32(cmnd[tau - 1]) : opxy::i32(cmnd[tau]);
    opxy::i32 s1 = opxy::i32(cmnd[tau]);
    opxy::i32 s2 = tau < opxy::i32(kMaxLag) ? opxy::i32(cmnd[tau + 1]) : s1;
    opxy::i32 denom = 2 * (s0 - 2 * s1 + s2);
    opxy::i32 delta_q8 = 0;
    if (denom != 0) {
        delta_q8 = ((s0 - s2) << 8) / denom;
        if (delta_q8 > 128) delta_q8 = 128;
        if (delta_q8 < -128) delta_q8 = -128;
    }
    opxy::i32 dec_q8 = (tau << 8) + delta_q8;
    if (dec_q8 < opxy::i32(kMinLag << 8)) dec_q8 = opxy::i32(kMinLag << 8);
    opxy::u32 period_q8 = opxy::u32(dec_q8) * kDecim;
    bool voiced = energy / kWindow >= 12;
    return pack_pitch(period_q8, opxy::u32(s1), voiced);
}

// Kit 008: the two pitch words around the playhead, unpacked once per hop
// instead of once per sample.
struct PitchPair {
    opxy::u32 index, p0, p1;
    bool v0, v1;
    PitchPair() : index(0xffffffffu), p0(0), p1(0), v0(false), v1(false) {}
};

static bool lookup_pitch(const opxy::u32* words, opxy::u32 hops, opxy::u32 frame, opxy::u32& period_q8,
                         PitchPair& pair) {
    if (!words || hops == 0) return false;
    opxy::i32 rel = opxy::i32(frame) - opxy::i32(kHop / 2);
    if (rel < 0) rel = 0;
    opxy::u32 i = opxy::u32(rel) / kHop;
    opxy::u32 frac = opxy::u32(rel) % kHop;
    if (i >= hops) i = hops - 1;
    if (pair.index != i) {
        unpack_pitch(words[kHeader + i], pair.p0, pair.v0);
        opxy::u32 j = i + 1 < hops ? i + 1 : i;
        unpack_pitch(words[kHeader + j], pair.p1, pair.v1);
        pair.index = i;
    }
    const opxy::u32 p0 = pair.p0, p1 = pair.p1;
    const bool v0 = pair.v0, v1 = pair.v1;
    if (!v0 && !v1) return false;
    if (!v0) { period_q8 = p1; return p1 != 0; }
    if (!v1) { period_q8 = p0; return p0 != 0; }
    period_q8 = p0 + opxy::u32((opxy::i32(p1) - opxy::i32(p0)) * opxy::i32(frac) / opxy::i32(kHop));
    return period_q8 != 0;
}

static void engine_clear(Engine& e) {
    e.frame = 0;
    e.frac_q16 = 0;
    e.begin = 0;
    e.end = 0;
    e.reverse = 0;
    e.finished = 1;
    e.smooth_q8 = 0;
    e.smooth_ready = 0;
    e.out_q8 = 0;
    e.next_grain_q8 = 0;
    e.voiced_mix = 0;
    e.last_mark = 0xffffffffu;
    e.grain_half = 0;
    e.origin = 0;
    e.held_pc = 0xffffffffu;
    e.target_cents = 0;
    e.lead_hop_q8 = 0;
    e.lead_half = 0;
    e.lead_mark = 0xffffffffu;
    e.ramp_q15 = 0;
    e.fq_cur = 4096u;
    e.prev_src_out = 0;
    e.frz_m = 0;
    e.frz_mode = 0;
    for (opxy::u32 i = 0; i < 4; ++i) {
        e.grains[i].src_frame = 0;
        e.grains[i].out_q8 = 0;
        e.grains[i].half = 0;
        e.grains[i].alive = 0;
    }
    for (opxy::u32 v = 0; v < 2; ++v) {
        e.harm[v].next_q8 = 0;
        e.harm[v].gain_q15 = 0;
        e.harm[v].hop_q8 = 0;
        e.harm[v].rate_q8 = 256;
        for (opxy::u32 i = 0; i < 4; ++i) {
            e.harm[v].grains[i].src_frame = 0;
            e.harm[v].grains[i].out_q8 = 0;
            e.harm[v].grains[i].half = 0;
            e.harm[v].grains[i].alive = 0;
        }
    }
}

static void engine_start(Engine& e, opxy::u32 begin, opxy::u32 end, bool reverse) {
    e.begin = begin;
    e.end = end;
    e.reverse = reverse ? 1u : 0u;
    e.finished = end <= begin + 1;
    e.smooth_q8 = 0;
    e.smooth_ready = 0;
    e.out_q8 = 0;
    e.next_grain_q8 = 0;
    e.voiced_mix = 0;
    e.last_mark = 0xffffffffu;
    e.grain_half = 0;
    e.held_pc = 0xffffffffu;
    e.target_cents = 0;
    e.lead_hop_q8 = 0;
    e.lead_half = 0;
    e.lead_mark = 0xffffffffu;
    for (opxy::u32 i = 0; i < 4; ++i) e.grains[i].alive = 0;
    for (opxy::u32 v = 0; v < 2; ++v) {
        e.harm[v].next_q8 = 0;
        e.harm[v].gain_q15 = 0;
        e.harm[v].hop_q8 = 0;
        e.harm[v].rate_q8 = 256;
        for (opxy::u32 i = 0; i < 4; ++i) e.harm[v].grains[i].alive = 0;
    }
    e.frame = reverse ? (end > begin ? end - 1 : begin) : begin;
    e.origin = e.frame;
    e.frac_q16 = 0;
    e.ramp_q15 = 0;
    e.fq_cur = 4096u;
    e.prev_src_out = 0;
    e.frz_m = 0;
    e.frz_mode = 0;
}

// Restart the lead and backing mark chains at the current frame, for a
// direction change, a trim that moved past the playhead, or a loop seam.
static void engine_rebase(Engine& e) {
    e.origin = e.frame;
    e.out_q8 = 0;
    e.next_grain_q8 = 0;
    e.last_mark = 0xffffffffu;
    e.grain_half = 0;
    e.lead_hop_q8 = 0;
    e.lead_half = 0;
    e.lead_mark = 0xffffffffu;
    e.prev_src_out = 0;
    for (unsigned i = 0; i < 4; ++i) e.grains[i].alive = 0;
    for (unsigned v = 0; v < 2; ++v) {
        e.harm[v].next_q8 = 0;
        for (unsigned i = 0; i < 4; ++i) e.harm[v].grains[i].alive = 0;
    }
}

static opxy::i32 play_q8(const Engine& e) {
    return opxy::i32(e.frame << 8) + opxy::i32(e.frac_q16 >> 8);
}

// Move one output sample along the source. `step` is a Q16 source advance.
// The integer frame and the fraction are separate so a 20 second region,
// 882000 frames, does not wrap the playhead.
static void advance_frame(Engine& e, opxy::u32 step) {
    const opxy::u32 whole = step >> 16;
    const opxy::u32 frac = step & 65535u;
    if (e.reverse) {
        opxy::u32 drop = whole;
        opxy::u32 new_frac = e.frac_q16;
        if (new_frac < frac) {
            drop += 1u;
            new_frac += 65536u - frac;
        } else {
            new_frac -= frac;
        }
        if (drop > e.frame || e.frame - drop < e.begin) {
            e.frame = e.begin;
            e.frac_q16 = 0;
            e.finished = 1;
            return;
        }
        e.frame -= drop;
        e.frac_q16 = new_frac;
        return;
    }
    opxy::u32 add = whole;
    opxy::u32 sum = e.frac_q16 + frac;
    if (sum >= 65536u) {
        add += 1u;
        sum -= 65536u;
    }
    if (add > 0xffffffffu - e.frame || e.frame + add >= e.end) {
        e.frame = e.end;
        e.frac_q16 = 0;
        e.finished = 1;
        return;
    }
    e.frame += add;
    e.frac_q16 = sum;
}

static opxy::u32 source_step_q16(opxy::u32 rate) {
    if (rate == 0 || rate == 44100u) return 65536u;
    opxy::u32 whole = rate / 44100u;
    opxy::u32 rem = rate % 44100u;
    return (whole << 16) + ((rem << 16) / 44100u);
}

static opxy::u32 to_output_q8(opxy::u32 period_q8, opxy::u32 rate) {
    if (rate == 0 || rate == 44100u) return period_q8;
    // period_q8 * 44100 / rate, split so the product stays in 32 bits.
    opxy::u32 q = period_q8 / rate;
    opxy::u32 r = period_q8 % rate;
    return q * 44100u + mul32(r, 44100u).lo / rate;
}

static Grain* alloc_grain(Engine& e) {
    Grain* dead = 0;
    Grain* oldest = &e.grains[0];
    for (opxy::u32 i = 0; i < 4; ++i) {
        if (!e.grains[i].alive) dead = &e.grains[i];
        if (e.grains[i].out_q8 <= oldest->out_q8) oldest = &e.grains[i];
    }
    return dead ? dead : oldest;
}

static opxy::u32 formant_q12(opxy::i32 cents) {
    if (cents > 1200) cents = 1200;
    if (cents < -1200) cents = -1200;
    opxy::u32 mag = cents >= 0 ? opxy::u32(cents) : opxy::u32(-cents);
    opxy::u32 oct = mag / 1200u;
    opxy::u32 ratio = exp_ratio_q12(mag % 1200u);
    // Kit 007: a negative shift is the reciprocal of the positive one. Kit 006
    // used the magnitude for both signs, so -3 and -6 sounded like +3 and +6.
    opxy::u32 q = cents >= 0 ? ratio << oct : ((4096u * 4096u + ratio / 2u) / ratio) >> oct;
    if (q < 1024u) q = 1024u;
    if (q > 16384u) q = 16384u;
    return q;
}

static opxy::i32 clamp_peak(opxy::i32 s) {
    if (s > kPeak) return kPeak;
    if (s < -kPeak) return -kPeak;
    return s;
}

static opxy::i32 apply_q15(opxy::i32 sample, opxy::u32 gain) {
    if (gain >= 32767u) return sample;
    bool neg = sample < 0;
    opxy::u32 mag = neg ? opxy::u32(-sample) : opxy::u32(sample);
    if (mag > 0x40000000u) mag = 0x40000000u;
    opxy::u32 hi = mag >> 16;
    opxy::u32 lo = mag & 65535u;
    opxy::u32 mixed = ((hi * gain) << 1) + ((lo * gain) >> 15);
    opxy::i32 out = opxy::i32(mixed);
    return neg ? -out : out;
}

// Semitones above `rel_pc`, walking `steps` tones of the scale mask.
// Chromatic has no diatonic third: steps 2 and 4 are fixed +4 and +7.
// Whole tone walks the mask, so steps 2 and 4 land on +4 and +8.
static opxy::i32 harmony_interval(opxy::u32 scale, opxy::u32 rel_pc, opxy::u32 steps) {
    if (steps == 0) return 0;
    if (scale >= kScaleCount) scale = 0;
    if (scale == 6) return steps >= 4 ? 700 : 400;
    if (rel_pc > 11u) rel_pc = 0;
    const opxy::u16 mask = kScaleMask[scale];
    int pc = static_cast<int>(rel_pc);
    unsigned walked = 0;
    int octaves = 0;
    for (int n = 0; n < 36 && walked < steps; ++n) {
        pc += 1;
        if (pc >= 12) {
            pc -= 12;
            octaves += 12;
        }
        if ((mask >> pc) & 1) ++walked;
    }
    int delta = octaves + pc - static_cast<int>(rel_pc);
    if (delta <= 0) delta += 12;
    return delta * 100;
}

static opxy::u32 relative_pc(const Engine& e, const Params& params) {
    const opxy::u32 rel = e.held_pc & 0xffu;
    if (rel <= 11u) return rel;
    const opxy::i32 cents = e.smooth_ready ? (e.smooth_q8 >> 8) : e.target_cents;
    int key = static_cast<int>(params.key);
    if (key < 0 || key > 11) key = 0;
    int abs_pc = wrap1200(cents) / 100;
    int out = (abs_pc - key + 12) % 12;
    return static_cast<opxy::u32>(out);
}

static void glide_u(opxy::u32& value, opxy::u32 target) {
    if (value + 256u < target) value += 256u;
    else if (value > target + 256u) value -= 256u;
    else value = target;
}

static void spawn_harm(Harm& h, unsigned slots, opxy::u32 src, opxy::u32 half, opxy::u32 center,
                       opxy::u32 hop, bool reverse) {
    if (slots < 1) slots = 1;
    if (slots > 4) slots = 4;
    Grain* dead = 0;
    Grain* oldest = &h.grains[0];
    for (unsigned i = 0; i < slots; ++i) {
        if (!h.grains[i].alive) dead = &h.grains[i];
        if (h.grains[i].out_q8 <= oldest->out_q8) oldest = &h.grains[i];
    }
    Grain* g = dead ? dead : oldest;
    g->src_frame = src;
    g->out_q8 = center;
    g->half = half ? half : 16u;
    // Kit 021: bits 4 and up keep the read rate the grain started with, so a
    // period change never moves a backing grain that is already sounding.
    const opxy::u32 rate = h.rate_q8 ? h.rate_q8 : 256u;
    g->alive = (reverse ? 2u : 1u) | (rate << 4);
    h.next_q8 = center + hop;
    h.hop_q8 = hop;
}

static opxy::i32 harm_wet(Harm& h, opxy::u32 out_q8, const opxy::SampleView& view) {
    opxy::i32 acc = 0;
    opxy::i32 wsum = 0;
    for (opxy::u32 g = 0; g < 4; ++g) {
        Grain& grain = h.grains[g];
        if (!grain.alive) continue;
        opxy::i32 k = opxy::i32(out_q8 - grain.out_q8) >> 8;
        opxy::i32 ad = k < 0 ? -k : k;
        if (ad >= opxy::i32(grain.half)) {
            if (k > 0) grain.alive = 0;
            continue;
        }
        opxy::i32 dir = (grain.alive & 3u) > 1u ? -1 : 1;
        opxy::i32 src_q8 = opxy::i32(grain.src_frame << 8) + dir * k * opxy::i32(grain.alive >> 4);
        opxy::i32 s = read_linear(view.data, view.frames, view.channels, src_q8);
        opxy::i32 w = opxy::i32(grain.half) - ad;
        acc += s * w;
        wsum += w;
    }
    if (wsum <= 0) return 0;
    // Kit 021: a thin weight sum (a gap in the chain after a hop change) is
    // not normalized up to full level, so the voice dips instead of jumping
    // to a far-off grain (the backing tick near 3.97 s in the kit 020 demo).
    const opxy::i32 floor_w = opxy::i32(h.hop_q8 >> 9);
    if (wsum < floor_w) wsum = floor_w;
    // Kit 008: the same rounded quotient, on magnitudes (unsigned divide).
    const opxy::u32 uw = opxy::u32(wsum), half_w = uw >> 1;
    return acc >= 0 ? opxy::i32((opxy::u32(acc) + half_w) / uw)
                    : -opxy::i32((opxy::u32(-acc) + half_w) / uw);
}

// About three quarters of the lead. The sum is clamped with the lead before
// the pad gain, so a count of 2 can reach the half-scale peak.
const opxy::u32 kBackingGain = 24576u;

// Kit 008: per-block memo of a backing voice's spacing. The interval walk,
// the hop scaling and the read-rate division depend only on these inputs,
// which change once per grain or per period, not per sample. Same results,
// a fraction of the cycles.
struct HarmCache {
    opxy::u32 rel, lead_hop, hop, half;
    opxy::u32 period, fq, rate;
    HarmCache() : rel(0xffffffffu), lead_hop(0), hop(0), half(0), period(0xffffffffu), fq(0), rate(0) {}
};

static opxy::i32 mix_harmony(Engine& e, const opxy::SampleView& view, const Params& params, opxy::u32 fq,
                             opxy::u32 period, bool voiced, opxy::i32 mixed, HarmCache* cache) {
    const opxy::u32 rel = relative_pc(e, params);
    opxy::i32 extra = 0;
    for (unsigned index = 0; index < 2; ++index) {
        Harm& h = e.harm[index];
        const bool on = voiced && params.voices > index && e.lead_hop_q8 && e.lead_mark != 0xffffffffu;
        const opxy::u32 target = on ? kBackingGain : 0u;
        glide_u(h.gain_q15, target);
        if (h.gain_q15 == 0 && target == 0) {
            h.next_q8 = 0;
            for (unsigned i = 0; i < 4; ++i) h.grains[i].alive = 0;
            continue;
        }
        if (on) {
            // Kit 021: every backing voice owns all four of its grain slots. Two
            // slots reused a grain that was still sounding whenever the hop or
            // window changed, which ticked.
            const unsigned slots = 4u;
            HarmCache& c = cache[index];
            if (c.rel != rel || c.lead_hop != e.lead_hop_q8) {
                const opxy::i32 interval = index == 0 && params.voices < 2
                    ? 1200
                    : harmony_interval(params.scale, rel, index == 0 ? 2u : 4u);
                opxy::u32 hop = scale_period_q8(e.lead_hop_q8, interval);
                if (hop < (16u << 8)) hop = 16u << 8;
                // Radius is one synthesis period. The lead window is two source
                // periods, and at a shorter hop that width averages a grain with
                // the opposite polarity of the next one, so the voice cancels.
                opxy::u32 half = hop >> 8;
                if (half < 12u) half = 12u;
                if (half > 700u) half = 700u;
                c.rel = rel;
                c.lead_hop = e.lead_hop_q8;
                c.hop = hop;
                c.half = half;
                c.period = 0xffffffffu;
            }
            const opxy::u32 hop = c.hop, half = c.half;
            if (c.period != period || c.fq != fq) {
                // One analysis period of source, played across one synthesis period,
                // then stretched by the same formant coefficient as the lead.
                opxy::u32 src_period = period < 16u ? 16u : period;
                opxy::u32 formant_q8 = fq >> 4;
                if (formant_q8 < 64u) formant_q8 = 64u;
                opxy::u32 rate_q8 = (src_period * formant_q8) / half;
                if (rate_q8 < 16u) rate_q8 = 16u;
                if (rate_q8 > 8192u) rate_q8 = 8192u;
                c.period = period;
                c.fq = fq;
                c.rate = rate_q8;
            }
            h.rate_q8 = c.rate;
            const bool due = h.next_q8 == 0 || e.out_q8 + (half << 8) >= h.next_q8;
            if (due) {
                opxy::u32 center = h.next_q8;
                if (center == 0 || center + (half << 8) < e.out_q8) center = e.out_q8;
                spawn_harm(h, slots, e.lead_mark, half, center, hop, e.reverse != 0);
            }
        }
        if (h.gain_q15) {
            opxy::i32 wet = harm_wet(h, e.out_q8, view);
            extra += (wet * opxy::i32(h.gain_q15)) >> 15;
        }
    }
    mixed += extra;
    if (mixed > 32767) mixed = 32767;
    if (mixed < -32767) mixed = -32767;
    return mixed;
}

const opxy::u32 kTailFade = 441u;

// `capture`, when set, receives each sample's tuned mix (lead, backing and
// formant, before the edge fades and the pad gain) at index out_q8 >> 8, up
// to `capture_len`. Kit 021 freeze renders and re-freezes through this.
static void engine_render(Engine& e, const opxy::SampleView& view, const opxy::u32* track, opxy::u32 hops,
                          const Params& params, opxy::i32 transpose_cents, opxy::u32 level_q27, opxy::i32* output,
                          opxy::i16* capture = 0, opxy::u32 capture_len = 0) {
    for (opxy::u32 i = 0; i < 64; ++i) output[i] = 0;
    // An empty or inverted trim is silence. The playhead stays where it is,
    // so restoring start < end continues this note instead of wrapping.
    if (!view.data || view.frames < 8 || e.end <= e.begin + 1) return;
    if (e.frame >= e.begin && e.frame < e.end && e.frame < view.frames) e.finished = 0;
    opxy::u32 rate = view.rate ? view.rate : 44100u;
    opxy::u32 step = source_step_q16(rate);
    opxy::u32 fq = formant_q12(params.formant_cents);
    if (transpose_cents > 4800) transpose_cents = 4800;
    if (transpose_cents < -4800) transpose_cents = -4800;
    opxy::u32 region_q15 = level_q27 >> 12;
    if (region_q15 > 32767u) region_q15 = 32767u;
    opxy::u32 gain = (region_q15 * params.level_q15) >> 15;
    const bool track_ok = track && hops && track[0] == kMagic && track[4] == kHop;
    const Feel feel = feel_for(params.amount_q15);
    const opxy::i32 alpha = glide_alpha(feel.tau);
    HarmCache cache[2];
    PitchPair pair;

    for (opxy::u32 i = 0; i < 64; ++i) {
        opxy::u32 frame = e.frame;
        if (frame < e.begin || frame >= e.end || frame >= view.frames) {
            e.finished = 1;
            output[i] = 0;
            continue;
        }
        opxy::u32 period_q8 = 0;
        bool voiced = track_ok && lookup_pitch(track, hops, frame, period_q8, pair);
        opxy::u32 src_period = period_q8 >> 8;
        opxy::i32 dry = 0;
        bool need_dry = params.mix_q15 < 32767u || e.voiced_mix < 32767u || !voiced;
        if (need_dry)
            dry = read_linear(view.data, view.frames, view.channels, play_q8(e));
        if (!voiced) {
            if (e.voiced_mix == 0) {
                e.last_mark = 0xffffffffu;
                e.next_grain_q8 = 0;
            }
        } else if (params.amount_q15 == 0) {
            // Open feel tracks the sung pitch with no glide, so a centered
            // formant rebuilds the waveform.
            e.held_pc = 0xffffffffu;
        } else {
            if (i == 0 || !e.smooth_ready) {
                retarget(e, params, period_to_midi_cents(period_q8, rate), transpose_cents);
            }
            glide_toward(e, e.target_cents, alpha);
        }
        if (voiced) {
            opxy::u32 period = period_q8 >> 8;
            if (period < 16u) period = 16u;
            const bool first = e.last_mark == 0xffffffffu;
            opxy::u32 half = e.grain_half ? e.grain_half : period;
            const bool due = first || e.out_q8 + (half << 8) >= e.next_grain_q8;
            if (due) {
                opxy::u32 src_out = to_output_q8(period_q8, rate) >> 8;
                if (src_out < 16) src_out = 16;
                // Kit 021 formant smoothing. A centered formant stays exactly
                // 4096, so formant 0 plays as before.
                if (fq != 4096u || e.fq_cur != 4096u) {
                    if (first) e.fq_cur = 4096u;
                    const opxy::u32 prev = e.prev_src_out;
                    if (prev) {
                        const opxy::u32 diff = src_out > prev ? src_out - prev : prev - src_out;
                        // A pitch move of more than about 4% in one period:
                        // relax halfway toward neutral before easing back.
                        if (diff * 24u > prev)
                            e.fq_cur = opxy::u32(opxy::i32(e.fq_cur) + ((4096 - opxy::i32(e.fq_cur)) >> 1));
                    }
                    const opxy::i32 d = opxy::i32(fq) - opxy::i32(e.fq_cur);
                    opxy::i32 move = d >= 0 ? (d + 3) >> 2 : -((-d + 3) >> 2);
                    e.fq_cur = opxy::u32(opxy::i32(e.fq_cur) + move);
                }
                e.prev_src_out = src_out;
                half = src_out * 4096u / e.fq_cur;
                if (half < 12) half = 12;
                if (half > 700) half = 700;
                e.grain_half = half;
                opxy::i32 source_cents = period_to_midi_cents(period_q8, rate);
                if (params.amount_q15 == 0) {
                    e.target_cents = source_cents + transpose_cents;
                    e.smooth_q8 = e.target_cents << 8;
                    e.smooth_ready = 1;
                } else {
                    retarget(e, params, source_cents, transpose_cents);
                }
                opxy::i32 moved = (e.smooth_q8 >> 8) - source_cents;
                opxy::u32 target_period = scale_period_q8(period_q8, moved);
                opxy::u32 hop_q8 = to_output_q8(target_period, rate);
                if (hop_q8 < (16u << 8)) hop_q8 = 16u << 8;
                // Kit 007: windows always overlap, so the sum of weights never
                // reaches zero between grains (that fell back to the dry read).
                if ((half << 1) < (hop_q8 >> 8) + 4u) {
                    half = ((hop_q8 >> 8) >> 1) + 2u;
                    if (half > 700) half = 700;
                    e.grain_half = half;
                }
                // Kit 007: the output mark chain never jumps. Each new grain is
                // centered one synthesis hop after the last, and never closer
                // than its own half window to now, so its window starts at
                // zero weight. Kit 006 snapped the center to the source mark
                // whenever the shift came within 8 cents of zero ("lock"),
                // which dropped grains in mid-window and clicked on every
                // note change and vibrato crossing.
                opxy::u32 center_q8 = first ? e.out_q8 + (half << 8) : e.next_grain_q8;
                if (center_q8 < e.out_q8 + (half << 8)) center_q8 = e.out_q8 + (half << 8);
                // Kit 021: with a formant shift the window can shrink from one
                // grain to the next. Widen this one so it still overlaps the
                // last, or the chain drops out between them and the next grain
                // starts at full level away from the dry read (a click).
                if (!first && (fq != 4096u || e.fq_cur != 4096u)) {
                    const opxy::u32 prev_end = ((e.next_grain_q8 - e.lead_hop_q8) >> 8) + e.lead_half;
                    const opxy::u32 c = center_q8 >> 8;
                    if (c + 4u > prev_end + half && half < 700u) {
                        half = c + 4u - prev_end;
                        if (half > 700u) half = 700u;
                        e.grain_half = half;
                        if (center_q8 < e.out_q8 + (half << 8)) center_q8 = e.out_q8 + (half << 8);
                    }
                }
                // Source marks follow the output time: step one period, and
                // repeat or skip a period when the chain drifts a period away
                // from where the output is in the source (TD-PSOLA).
                // 32-bit only: the device runtime has no 64-bit multiply.
                const opxy::u32 center = center_q8 >> 8;
                const opxy::i32 travel = opxy::i32((center >> 16) * step + (((center & 65535u) * (step >> 1)) >> 15));
                const opxy::i32 expect = e.reverse ? opxy::i32(e.origin) - travel : opxy::i32(e.origin) + travel;
                const opxy::i32 dir = e.reverse ? -1 : 1;
                opxy::i32 g = first ? expect : opxy::i32(e.last_mark) + dir * opxy::i32(period);
                if (!first) {
                    const opxy::i32 ahead = (g - expect) * dir;
                    if (ahead > opxy::i32(period)) g -= dir * opxy::i32(period);
                    else if (ahead < -opxy::i32(period)) g += dir * opxy::i32(period);
                }
                if (g < opxy::i32(e.begin)) g = opxy::i32(e.begin);
                if (g < 0) g = 0;
                opxy::u32 guess = opxy::u32(g);
                opxy::u32 rad = first ? period / 2u : period / 8u;
                if (rad < 6u) rad = 6u;
                if (rad > period / 2u) rad = period / 2u;
                opxy::u32 lo = guess > rad ? guess - rad : e.begin;
                opxy::u32 hi = guess + rad;
                if (hi > e.end) hi = e.end;
                if (hi > view.frames) hi = view.frames;
                if (lo < e.begin) lo = e.begin;
                opxy::i32 best = -32768;
                opxy::u32 at = lo;
                if (lo < hi) {
                    at = guess < hi && guess >= lo ? guess : lo;
                    for (opxy::u32 f = lo; f < hi; ++f) {
                        opxy::i32 s = read_mono(view.data, view.frames, view.channels, f);
                        if (s > best) { best = s; at = f; }
                    }
                }
                // Near unity the grain reads the source exactly where the
                // output is, so an untuned note plays back sample-true. This
                // only picks what a new grain reads (formant 0 only); nothing already sounding
                // moves, so crossing this band cannot click.
                if (fq == 4096u && moved > -8 && moved < 8 && expect >= opxy::i32(e.begin) && opxy::u32(expect) < e.end
                    && opxy::u32(expect) < view.frames) at = opxy::u32(expect);
                Grain* grain = alloc_grain(e);
                grain->src_frame = at;
                grain->out_q8 = center_q8;
                grain->half = half;
                // Bits 4 and up carry this grain's own formant ratio, so an
                // easing formant never moves a grain that is already sounding.
                grain->alive = (e.reverse ? 2u : 1u) | (e.fq_cur << 4);
                e.last_mark = at;
                e.next_grain_q8 = center_q8 + hop_q8;
                e.lead_hop_q8 = hop_q8;
                e.lead_half = half;
                e.lead_mark = at;
            }
        }
        opxy::i32 acc = 0;
        opxy::i32 wsum = 0;
        for (opxy::u32 g = 0; g < 4; ++g) {
            Grain& grain = e.grains[g];
            if (!grain.alive) continue;
            opxy::i32 k = opxy::i32(e.out_q8 - grain.out_q8) >> 8;
            opxy::i32 ad = k < 0 ? -k : k;
            if (ad >= opxy::i32(grain.half)) {
                if (k > 0) grain.alive = 0;
                continue;
            }
            // alive 2 reads the grain backward, so a reversed mark chain
            // rebuilds the waveform in reverse. The window weights stay the same.
            opxy::i32 dir = (grain.alive & 3u) > 1u ? -1 : 1;
            opxy::i32 src_q8 = opxy::i32(grain.src_frame << 8) + dir * ((k * opxy::i32(grain.alive >> 4)) >> 4);
            opxy::i32 s = read_linear(view.data, view.frames, view.channels, src_q8);
            opxy::i32 w = opxy::i32(grain.half) - ad;
            acc += s * w;
            wsum += w;
        }
        opxy::i32 wet = 0;
        if (wsum > 0) {
            // Kit 008: the same rounded quotient, on magnitudes (unsigned divide).
            const opxy::u32 uw = opxy::u32(wsum), half_w = uw >> 1;
            wet = acc >= 0 ? opxy::i32((opxy::u32(acc) + half_w) / uw)
                           : -opxy::i32((opxy::u32(-acc) + half_w) / uw);
        }
        if (wsum == 0) {
            if (!need_dry)
                dry = read_linear(view.data, view.frames, view.channels, play_q8(e));
            wet = dry;
        }
        // Kit 006: voiced/unvoiced crossfade over about 6 ms instead of 1.5 ms.
        opxy::u32 target_mix = voiced ? 32767u : 0u;
        if (e.voiced_mix + 128u < target_mix) e.voiced_mix += 128u;
        else if (e.voiced_mix > target_mix + 128u) e.voiced_mix -= 128u;
        else e.voiced_mix = target_mix;
        opxy::u32 wet_amt = (params.mix_q15 * e.voiced_mix) >> 15;
        opxy::i32 mixed = dry + ((wet - dry) * opxy::i32(wet_amt) >> 15);
        if (mixed > 32767) mixed = 32767;
        if (mixed < -32767) mixed = -32767;
        // Count 0 and a settled gain of 0 skip the backing loops, so today's
        // lead cost stays. A falling gain finishes the grains it already started.
        if (params.voices | e.harm[0].gain_q15 | e.harm[1].gain_q15)
            mixed = mix_harmony(e, view, params, e.fq_cur, src_period, voiced, mixed, cache);
        if (capture) {
            const opxy::u32 at = e.out_q8 >> 8;
            if (at < capture_len) capture[at] = opxy::i16(mixed);
        }
        // Edge fades: about 10 ms into the trim end (or start when reversed),
        // and about 3 ms in after a start or a loop seam, so neither clicks.
        const opxy::u32 left = e.reverse ? frame - e.begin + 1u : e.end - frame;
        opxy::u32 edge = left < kTailFade ? left * (32767u / kTailFade) : 32767u;
        if (e.ramp_q15 < 32767u) {
            e.ramp_q15 = e.ramp_q15 + 256u > 32767u ? 32767u : e.ramp_q15 + 256u;
            if (e.ramp_q15 < edge) edge = e.ramp_q15;
        }
        output[i] = clamp_peak(apply_q15(mixed << 14, edge >= 32767u ? gain : (gain * edge) >> 15));

        advance_frame(e, step);
        e.out_q8 += 256u;
        if (e.finished && params.loop) {
            e.frame = e.reverse ? e.end - 1u : e.begin;
            e.frac_q16 = 0;
            e.finished = 0;
            engine_rebase(e);
            e.ramp_q15 = 0;
        }
    }
}
// Kit 021 freeze. After the pitch words the analysis holds a frozen render:
//   [kHeader + hops]     kFreezeMagic
//   [+1]                 settings key the render was made with
//   [+2]                 state: 0 empty, 1 recording, 2 valid
//   [+3]                 valid length in output samples
//   [+4]                 recording owner (engine address), 0 when none
//   [+5]                 length in output samples (44.1 kHz)
//   [+6]                 formant cents the render was made with (kit 025)
//   [+7]                 tune mix / 256 the render was made with (kit 025)
//   [+8]                 first valid output sample (kit 025: any start trim)
//   [+9]                 unused
//   [+kFreezeHeader...]  i16 tuned mix, two per word
// Kit 025: samples [+8, +3) are valid; each sample (each key) holds its own.
// The whole sampleAnalysis budget (2 MiB) holds one 20 second sample this
// way. A sample whose freeze would not fit asks for pitch words only.
#define VOCALTUNE_FREEZE 1 // kit 021: drivers can test for the freeze API
const opxy::u32 kFreezeMagic = 0x56544631; // "VTF1"
const opxy::u32 kFreezeHeader = 10;
const opxy::u32 kAnalysisBudgetWords = 2097152u / 4u;
const opxy::u32 kFreezeEmpty = 0, kFreezeRecording = 1, kFreezeValid = 2;

// Output samples for `frames` source frames at `rate`, 32-bit only.
static opxy::u32 output_length(opxy::u32 frames, opxy::u32 rate) {
    if (rate == 0 || rate == 44100u) return frames;
    const opxy::u32 q = frames / rate, r = frames % rate;
    return q * 44100u + mul32(r, 44100u).lo / rate;
}

// Source frame to output index, same split.
static opxy::u32 output_index(opxy::u32 frame, opxy::u32 rate) { return output_length(frame, rate); }

static opxy::u32 pitch_words(const opxy::SampleView& sample) {
    if (!sample.data || sample.frames < kHop * 2) return 0;
    if (sample.channels != 1 && sample.channels != 2) return 0;
    opxy::u32 frames = sample.frames > kMaxFrames ? kMaxFrames : sample.frames;
    return kHeader + (frames + kHop - 1) / kHop;
}

static opxy::u32 freeze_length(const opxy::SampleView& sample) {
    const opxy::u32 frames = sample.frames > kMaxFrames ? kMaxFrames : sample.frames;
    return output_length(frames, sample.rate ? sample.rate : 44100u);
}

}
extern "C" opxy::u32 sdk_sample_analysis_room_bytes __attribute__((weak));
extern "C" void sdk_sample_publish_barrier() __attribute__((weak));
namespace vocaltune {
// Kit 025: the 2 MiB budget is shared by every prepared sample. A freeze is
// asked for only when it fits in the room still left with 128 KiB spare,
// so later samples always get their pitch words (tuning) even when the
// freeze no longer fits; those keys play live (kit 026 caption: Error).
const opxy::u32 kPitchReserveWords = 32768u;
static opxy::u32 analysis_words(const opxy::SampleView& sample) {
    const opxy::u32 pitch = pitch_words(sample);
    if (!pitch) return 0;
    const opxy::u32 total = pitch + kFreezeHeader + (freeze_length(sample) + 1u) / 2u;
    opxy::u32 room = kAnalysisBudgetWords;
    if (&sdk_sample_analysis_room_bytes) {
        const opxy::u32 r = sdk_sample_analysis_room_bytes / 4u;
        if (r < room) room = r;
    }
    // A 20 s freeze (about 1.7 MiB) still fits beside the reserve.
    if (total + kPitchReserveWords <= room) return total;
    return pitch;
}

// What a pad wants frozen. The sample machine fills this in (the last pad
// edited or assigned), and prepare reads it when the sample is loaded.
struct FreezeRequest {
    opxy::u32 valid;
    opxy::u32 key;
    Params params;
    opxy::u32 frames;  // kit 025: the sample this pad was assigned (0 any)
    opxy::u32 rate;
    opxy::u32 want;    // kit 025d: the pad has freeze on, so the GUI keeps it rendered
};

// Kit 021: one isolated voiced hop (a breath or a consonant that read as
// pitch) and one-hop octave slips are cleaned up after analysis, so no
// lone grain train starts there.
static void clean_track(opxy::u32* words, opxy::u32 hops) {
    for (opxy::u32 i = 0; i < hops; ++i) {
        opxy::u32 p; bool v;
        unpack_pitch(words[kHeader + i], p, v);
        if (!v) continue;
        opxy::u32 pa = 0, pb = 0; bool va = false, vb = false;
        if (i > 0) unpack_pitch(words[kHeader + i - 1], pa, va);
        if (i + 1 < hops) unpack_pitch(words[kHeader + i + 1], pb, vb);
        // A voiced hop with no voiced neighbour (5.8 ms) is a detector
        // flicker in breath or a consonant: unvoice it.
        if (!va && !vb) { words[kHeader + i] = 0; continue; }
        if (va && vb) {
            const opxy::u32 lo = pa < pb ? pa : pb, hi = pa < pb ? pb : pa;
            if (hi - lo <= lo / 10u) {
                const opxy::u32 mid = (pa + pb) >> 1;
                const opxy::u32 d = p > mid ? p - mid : mid - p;
                if (d > mid / 4u) words[kHeader + i] = (words[kHeader + i] & ~0xfffffu) | (mid & 0xfffffu);
            }
        }
    }
}

struct Preparation {
    opxy::SampleView sample;
    opxy::u32* storage;
    opxy::u32 storage_words;
    opxy::u32 rate;
    opxy::u32 analyzed;
    opxy::u32 hop_count;
    opxy::u32 hop_done;
    opxy::u32 failed;
    opxy::u32 freeze_len;  // output samples to freeze, 0 when the freeze did not fit
    opxy::u32 freeze_done;
    opxy::u32 cleaned;
    FreezeRequest request;
    Engine engine;
};

// Pad word key of sample_defaults() with play mode 0 (sample.cpp checks it).
const opxy::u32 kDefaultFreezeKey = 0xe000u | 135u;

// The last pad edited or assigned (sample.cpp writes it). Prepare freezes
// with it, or with the default pad when nothing was set yet.
static FreezeRequest g_freeze_request;
// Kit 025: each assigned sample keeps its own pad's request, so prepare
// renders every key with its own settings, not the last pad touched.
const opxy::u32 kRequests = 16;
static FreezeRequest g_requests[kRequests];
static opxy::u32 g_request_next;

// Kit 025c: a request names its sample by loaded frames; rate 0 (from the
// drum page, which knows only the frames) matches any rate.
static bool request_for(const FreezeRequest& r, opxy::u32 frames, opxy::u32 rate) {
    return r.valid && r.frames == frames && (r.rate == rate || r.rate == 0 || rate == 0);
}

static void post_request(const FreezeRequest& r) {
    g_freeze_request = r;
    if (!r.frames) return;
    for (opxy::u32 i = 0; i < kRequests; ++i)
        if (request_for(g_requests[i], r.frames, r.rate)) {
            FreezeRequest k = r;
            if (!k.rate) k.rate = g_requests[i].rate;
            g_requests[i] = k;
            return;
        }
    g_requests[g_request_next] = r;
    g_request_next = (g_request_next + 1u) % kRequests;
}

// strict: only this sample's own request (the worker refresh), no fallback.
static FreezeRequest freeze_request(const opxy::SampleView& sample, bool strict = false) {
    const opxy::u32 rate = sample.rate ? sample.rate : 44100u;
    for (opxy::u32 i = 0; i < kRequests; ++i)
        if (request_for(g_requests[i], sample.frames, rate)) return g_requests[i];
    FreezeRequest r;
    r.valid = 0;
    if (strict) return r;
    if (g_freeze_request.valid) return g_freeze_request;
    r.valid = 1;
    r.key = kDefaultFreezeKey;
    Params d = {0, 0, 32767, 0, 32767, 0, 600, 32767, 0, 0};
    r.params = d;
    r.frames = 0;
    r.rate = 0;
    r.want = 0;
    return r;
}

// Kit 025c freeze status, written only on the file worker (prepare and
// refresh) and read by the drum page caption on the GUI role. The SDK's own
// progress overlay reads worker state the same way (sample_cache.cpp).
const opxy::u32 kInfoNone = 0, kInfoRendering = 1, kInfoFrozen = 2, kInfoFull = 3;
struct FrozenInfo {
    volatile opxy::u32 frames, key, state, percent;
    volatile opxy::u32 tag;  // kit 025d: the live formant and tune mix it was made with
};
const opxy::u32 kInfos = 16;
static FrozenInfo g_info[kInfos];
static opxy::u32 g_info_next;
static opxy::u32 g_info_renders;  // completed freeze renders, for the caption diagnostic

static FrozenInfo* find_info(opxy::u32 frames) {
    for (opxy::u32 i = 0; i < kInfos; ++i)
        if (g_info[i].state != kInfoNone && g_info[i].frames == frames) return &g_info[i];
    return 0;
}

// Kit 025c: stores before this complete before stores after it.
static void publish_barrier() {
    if (sdk_sample_publish_barrier) sdk_sample_publish_barrier();
}

// Kit 025d: the formant and tune mix a render was made with, so the caption
// shows a stale render (a knob moved) as rendering, not Frozen.
static opxy::u32 freeze_tag(const Params& p) {
    return ((opxy::u32(p.formant_cents) & 0xffffu) << 8) | ((p.mix_q15 >> 8) & 0xffu);
}

static void set_info(opxy::u32 frames, opxy::u32 key, opxy::u32 state, opxy::u32 percent, opxy::u32 tag = 0) {
    FrozenInfo* f = find_info(frames);
    if (!f) {
        f = &g_info[g_info_next];
        g_info_next = (g_info_next + 1u) % kInfos;
        f->state = kInfoNone;
        f->frames = frames;
    }
    f->key = key;
    f->tag = tag;
    f->percent = percent;
    publish_barrier();
    f->state = state;
}

static bool prepare_begin(Preparation& job, const opxy::SampleView& sample, opxy::u32* storage, opxy::u32 words) {
    job.sample = sample;
    job.storage = storage;
    job.storage_words = words;
    job.rate = sample.rate ? sample.rate : 44100u;
    job.analyzed = sample.frames > kMaxFrames ? kMaxFrames : sample.frames;
    job.hop_count = job.analyzed / kHop;
    job.hop_done = 0;
    job.failed = 0;
    job.freeze_len = 0;
    job.freeze_done = 0;
    job.cleaned = 0;
    opxy::u32 need = pitch_words(sample);
    if (!storage || !need || words < need || job.hop_count == 0) {
        job.failed = 1;
        return false;
    }
    for (opxy::u32 i = 0; i < words; ++i) storage[i] = 0;
    storage[0] = kMagic;
    storage[1] = sample.frames;
    storage[2] = job.rate;
    storage[3] = sample.channels;
    storage[4] = kHop;
    storage[5] = job.hop_count;
    storage[6] = job.analyzed;
    storage[7] = 1;
    const opxy::u32 len = freeze_length(sample);
    const opxy::u32 at = kHeader + job.hop_count;
    if (words >= at + kFreezeHeader + (len + 1u) / 2u) {
        job.freeze_len = len;
        storage[at] = kFreezeMagic;
        storage[at + 5] = len;
        storage[at + 2] = kFreezeEmpty;
    }
    return true;
}

static opxy::i16* freeze_samples(opxy::u32* words, opxy::u32 hops) {
    return reinterpret_cast<opxy::i16*>(words + kHeader + hops + kFreezeHeader);
}

static opxy::PrepareStatus prepare_step(Preparation& job, opxy::u32 budget, opxy::u32& cursor) {
    if (job.failed || !job.storage) return opxy::prepare_failed;
    opxy::u32 hops_budget = budget / kHop;
    if (hops_budget < 1) hops_budget = 1;
    opxy::u32 n = 0;
    if (job.hop_done < job.hop_count) {
        while (job.hop_done < job.hop_count && n < hops_budget) {
            job.storage[kHeader + job.hop_done] = analyze_hop(job.sample, job.analyzed, job.hop_done);
            ++job.hop_done;
            ++n;
        }
        cursor = job.hop_done * kHop;
        if (cursor > job.sample.frames) cursor = job.sample.frames;
        if (job.hop_done < job.hop_count || job.freeze_len) {
            if (job.freeze_len) cursor >>= 1; // the freeze is the second half
            return opxy::prepare_running;
        }
    }
    if (!job.cleaned) {
        clean_track(job.storage, job.hop_count);
        job.cleaned = 1;
    }
    if (job.freeze_len && job.freeze_done < job.freeze_len) {
        opxy::u32* head = job.storage + kHeader + job.hop_count;
        if (job.freeze_done == 0) {
            job.request = freeze_request(job.sample);
            head[1] = job.request.key;
            head[6] = opxy::u32(job.request.params.formant_cents);
            head[7] = job.request.params.mix_q15 >> 8;
            head[8] = 0;
            head[2] = kFreezeRecording;
            engine_clear(job.engine);
            engine_start(job.engine, 0, job.analyzed, false);
            set_info(job.sample.frames, job.request.key, kInfoRendering, 0, freeze_tag(job.request.params));
        }
        // `budget` source frames, rounded to whole 64-sample blocks.
        opxy::u32 blocks = budget / 64u;
        if (blocks < 1) blocks = 1;
        opxy::i16* data = freeze_samples(job.storage, job.hop_count);
        opxy::i32 scratch[64];
        Params p = job.request.params;
        p.loop = 0;
        while (blocks-- && job.freeze_done < job.freeze_len) {
            engine_render(job.engine, job.sample, job.storage, job.hop_count, p, 0, 0x7ffffffu, scratch,
                          data, job.freeze_len);
            job.freeze_done += 64u;
            if (job.engine.finished) {
                for (opxy::u32 i = job.engine.out_q8 >> 8; i < job.freeze_len; ++i) data[i] = 0;
                job.freeze_done = job.freeze_len;
            }
        }
        if (job.freeze_done >= job.freeze_len) {
            job.freeze_done = job.freeze_len;
            head[3] = job.freeze_len;
            head[4] = 0;
            head[2] = job.request.valid ? kFreezeValid : kFreezeEmpty;
            set_info(job.sample.frames, job.request.key, kInfoFrozen, 100, freeze_tag(job.request.params));
            ++g_info_renders;
        } else
            set_info(job.sample.frames, job.request.key, kInfoRendering,
                     opxy::u32(mul32(job.freeze_done, 100u).lo / job.freeze_len), freeze_tag(job.request.params));
        cursor = (job.sample.frames >> 1) + opxy::u32(mul32(job.freeze_done, job.sample.frames >> 1).lo / job.freeze_len);
        if (job.freeze_done < job.freeze_len) return opxy::prepare_running;
    }
    if (!job.freeze_len) set_info(job.sample.frames, 0, kInfoFull, 0);
    cursor = job.sample.frames;
    return opxy::prepare_done;
}

// Kit 025d: the freeze renders in small steps from the GUI frame hook
// (sdk_sample_analysis_gui, called once per screen frame on the device, the
// same hook that draws the SDK's loading overlay). The kit 025c worker
// refresh never ran: the stock file worker only wakes for a load. Each frame
// renders kGuiBlocks 64-sample blocks of one sample whose pad wants a freeze
// with other settings than the ones it holds, so a settings change while
// frozen re-renders by itself. Audio plays live while head[2] is not valid.
const opxy::u32 kGuiBlocks = 16u;
struct GuiJob {
    opxy::u32* words;
    opxy::u32 key, formant, mix, done;
    Params params;
    Engine engine;
};
static GuiJob g_gui;
static opxy::u32 g_gui_blocks;  // blocks rendered on the GUI, for tests

static bool head_matches(const volatile opxy::u32* head, const FreezeRequest& r) {
    return head[2] == kFreezeValid && head[1] == r.key && head[6] == opxy::u32(r.params.formant_cents) &&
           head[7] == (r.params.mix_q15 >> 8);
}

static opxy::u32 gui_freeze_step(const opxy::SampleView& sample, opxy::u32* words, opxy::u32 count,
                                 opxy::u32 blocks = kGuiBlocks) {
    if (!words || !sample.data || count <= kHeader || words[0] != kMagic || words[1] != sample.frames ||
        words[4] != kHop)
        return 0;
    const opxy::u32 hops = words[5], analyzed = words[6], at = kHeader + hops;
    const FreezeRequest req = freeze_request(sample, true);
    if (!req.valid || !req.want) return 0;
    if (count < at + kFreezeHeader || words[at] != kFreezeMagic) {
        set_info(sample.frames, req.key, kInfoFull, 0, freeze_tag(req.params));
        return 0;
    }
    volatile opxy::u32* vh = words + at;
    const opxy::u32 len = vh[5];
    if (!len || count < at + kFreezeHeader + (len + 1u) / 2u) {
        set_info(sample.frames, req.key, kInfoFull, 0, freeze_tag(req.params));
        return 0;
    }
    GuiJob& j = g_gui;
    const opxy::u32 formant = opxy::u32(req.params.formant_cents), mix = req.params.mix_q15 >> 8;
    if (head_matches(vh, req)) {
        if (j.words == words) j.words = 0;
        const FrozenInfo* f = find_info(sample.frames);
        if (!f || f->state != kInfoFrozen || f->key != req.key || f->tag != freeze_tag(req.params)) set_info(sample.frames, req.key, kInfoFrozen, 100, freeze_tag(req.params));
        return 0;
    }
    if (j.words != words || j.key != req.key || j.formant != formant || j.mix != mix || vh[2] != kFreezeRecording) {
        // Start (or restart for new settings): audio plays live meanwhile.
        vh[2] = kFreezeRecording;
        publish_barrier();
        vh[1] = req.key;
        vh[6] = formant;
        vh[7] = mix;
        vh[8] = 0;
        j.words = words;
        j.key = req.key;
        j.formant = formant;
        j.mix = mix;
        j.done = 0;
        j.params = req.params;
        j.params.loop = 0;
        engine_clear(j.engine);
        engine_start(j.engine, 0, analyzed, false);
        set_info(sample.frames, req.key, kInfoRendering, 0, freeze_tag(req.params));
    }
    opxy::i16* data = reinterpret_cast<opxy::i16*>(words + at + kFreezeHeader);
    opxy::i32 scratch[64];
    while (blocks-- && j.done < len) {
        engine_render(j.engine, sample, words, hops, j.params, 0, 0x7ffffffu, scratch, data, len);
        j.done += 64u;
        ++g_gui_blocks;
        if (j.engine.finished) {
            for (opxy::u32 i = j.engine.out_q8 >> 8; i < len; ++i) data[i] = 0;
            j.done = len;
        }
    }
    if (j.done >= len) {
        vh[3] = len;
        vh[4] = 0;
        publish_barrier();
        vh[2] = kFreezeValid;
        j.words = 0;
        set_info(sample.frames, req.key, kInfoFrozen, 100, freeze_tag(req.params));
        ++g_info_renders;
    } else
        set_info(sample.frames, req.key, kInfoRendering, opxy::u32(mul32(j.done, 100u).lo / len), freeze_tag(req.params));
    return 1;
}

static bool prepared(const Preparation& job, opxy::SampleAnalysis& out) {
    if (job.failed || !job.storage || job.hop_done < job.hop_count) return false;
    if (job.freeze_done < job.freeze_len) return false;
    out.sample = job.sample;
    out.words = job.storage;
    out.word_count = kHeader + job.hop_count + (job.freeze_len ? kFreezeHeader + (job.freeze_len + 1u) / 2u : 0u);
    out.info = job.hop_count;
    return out.word_count <= job.storage_words;
}

// Kit 021 frozen playback: the tuned mix comes from the analysis, so a
// block costs a read, the edge fades and the gain. The playhead and loop
// behave as engine_render's do.
static void frozen_render(Engine& e, const opxy::SampleView& view, const opxy::i16* data, opxy::u32 valid_from,
                          opxy::u32 valid_len, const Params& params, opxy::u32 level_q27, opxy::i32* output) {
    for (opxy::u32 i = 0; i < 64; ++i) output[i] = 0;
    if (!view.data || view.frames < 8 || e.end <= e.begin + 1) return;
    if (e.frame >= e.begin && e.frame < e.end && e.frame < view.frames) e.finished = 0;
    const opxy::u32 rate = view.rate ? view.rate : 44100u;
    const opxy::u32 step = source_step_q16(rate);
    opxy::u32 region_q15 = level_q27 >> 12;
    if (region_q15 > 32767u) region_q15 = 32767u;
    const opxy::u32 gain = (region_q15 * params.level_q15) >> 15;
    for (opxy::u32 i = 0; i < 64; ++i) {
        const opxy::u32 frame = e.frame;
        if (frame < e.begin || frame >= e.end || frame >= view.frames) {
            e.finished = 1;
            continue;
        }
        opxy::i32 mixed = 0;
        if (e.frz_m >= valid_from && e.frz_m < valid_len) mixed = opxy::i32(data[e.frz_m]);
        const opxy::u32 left = e.end - frame;
        opxy::u32 edge = left < kTailFade ? left * (32767u / kTailFade) : 32767u;
        if (e.ramp_q15 < 32767u) {
            e.ramp_q15 = e.ramp_q15 + 256u > 32767u ? 32767u : e.ramp_q15 + 256u;
            if (e.ramp_q15 < edge) edge = e.ramp_q15;
        }
        output[i] = clamp_peak(apply_q15(mixed << 14, edge >= 32767u ? gain : (gain * edge) >> 15));
        advance_frame(e, step);
        ++e.frz_m;
        e.out_q8 += 256u;
        if (e.finished && params.loop) {
            e.frame = e.begin;
            e.frac_q16 = 0;
            e.finished = 0;
            engine_rebase(e);
            e.frz_m = output_index(e.begin, rate);
            e.ramp_q15 = 0;
        }
    }
}

}
