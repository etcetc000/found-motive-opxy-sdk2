// Cloud: a granular sample engine for the OP-XY (kit 009).
// MIT, copyright 2026 Open-XY contributors. Built on etcetc000's open-xy SDK.
//
// Up to sixteen Hann-windowed grains per voice read the recorded or loaded
// sample (kit 013: a lush cloud by default, every encoder a strong job). Since kit 010 it plays on the drum page (page 7), like Vocal Tune:
// each pad keeps its grain settings in its pad word. A playhead scans the trimmed region (or freezes); every grain
// starts near it with optional position, pitch and pan spray. Integer math
// only: 32-bit words, no float, no 64-bit helpers; divides run once per
// block or once per grain, never per sample.
#include <opxy/sampling/SampleView.hpp>
#include <opxy/sample_engine/SampleEngine.hpp>
#include <opxy/math/Q31.hpp>
#include "tables.hpp"

namespace cloudpad {
using opxy::i32;
using opxy::u32;

static const u32 kGrains = 16;          // grain cap, from the CPU budget
static const u32 kC4 = 25480118u;       // pitch increment of C4 at 44.1 kHz
static const u32 kMaxRatio = 8u << 16;  // read speed cap, Q16

struct Grain {
    const opxy::i16* ptr;  // current frame
    opxy::u16 left;  // At most 500 ms at 44100 Hz, or 22050 samples.
    opxy::u16 frac;  // Q16 fraction
    u32 step;      // Q16 read speed
    u32 phase;     // window phase, 2^32 per grain
    u32 phase_inc;
    opxy::i16 gain_l, gain_r;  // Q15, at most 26214
    opxy::u8 delay;            // first frame in the block, 0..63
    bool reverse;
    bool active;
};

struct Voice {
    opxy::SampleView sample;
    u32 rate_q16;   // Fixed for the lifetime of this sample binding.
    Grain grain[kGrains];
    u32 head;       // playhead offset in the region, frames
    u32 head_frac;  // Q16
    i32 countdown;  // samples until the next grain
    u32 rng;
    u32 primed;     // kit 030: 0 until the first block of a note fills the cloud
    u32 fade;       // kit 030: fade-in so far, samples (0..kFade)
};
// Kit 030: a new note no longer swells in grain by grain (the first 200 ms
// grain only peaks after 100 ms, and the cloud took a full grain length to
// reach its density, so a quick tap of a fresh pad was nearly silent). The
// first block starts the whole cloud at once, its grains already spread
// through their windows as if it had been playing, under a 3 ms fade-in.
static const u32 kFade = 128;

static u32 div_q16(u32 num, u32 den);

void initialize(Voice& voice, const opxy::SampleView& sample) {
    voice.sample = sample;
    voice.rate_q16 = div_q16(sample.rate ? sample.rate : 44100, 44100);
    voice.rng = 0x1234567u;
    for (u32 g = 0; g < kGrains; ++g) voice.grain[g].active = false;
    voice.head = voice.head_frac = 0;
    voice.countdown = 0;
    voice.primed = 0;
    voice.fade = 0;
}

void start(Voice& voice) {
    for (u32 g = 0; g < kGrains; ++g) voice.grain[g].active = false;
    voice.head = voice.head_frac = 0;
    voice.countdown = 0;
    voice.primed = 0;
    voice.fade = 0;
}

static u32 rand32(Voice& v) {
    v.rng ^= v.rng << 13;
    v.rng ^= v.rng >> 17;
    v.rng ^= v.rng << 5;
    return v.rng;
}
// Signed random in [-1024, 1023].
static i32 rand_bi(Voice& v) { return i32(rand32(v) >> 21) - 1024; }

// 2^(cents/1200) in Q16, cents clamped to -4800..4800.
static u32 cents_ratio(i32 cents) {
    if (cents > 4800) cents = 4800;
    if (cents < -4800) cents = -4800;
    i32 octave = 0;
    while (cents < 0) { cents += 1200; --octave; }
    while (cents >= 1200) { cents -= 1200; ++octave; }
    u32 r = (kSemitone[cents / 100] * (kCent[cents % 100] >> 4)) >> 12;
    return octave >= 0 ? r << octave : r >> -octave;
}

// a * b in Q16 with a <= 2^20 and b < 2^31 / 16, no overflow.
static u32 mul_q16(u32 a, u32 b) {
    return (a >> 16) * b + (((a & 0xffffu) * (b >> 4)) >> 12);
}

// (num << 16) / den by restoring long division, 32-bit only. den < 2^31.
static u32 div_q16(u32 num, u32 den) {
    if (den == 0) return 0;
    u32 q = num / den, r = num % den;
    if (q >= 0x10000u) return 0xffffffffu;
    for (u32 i = 0; i < 16; ++i) {
        r <<= 1;
        q <<= 1;
        if (r >= den) { r -= den; q |= 1; }
    }
    return q;
}

// 16 by 16 multiply, which the Blackfin does in one cycle.
static inline i32 mul16(i32 a, i32 b) { return i32(opxy::i16(a)) * i32(opxy::i16(b)); }

// Adds one grain into the block's Q27 sums, from its start offset to the
// block end or the grain's end. Reads two neighbouring frames per sample.
// The read never passes the span checked at spawn, so the loop only counts.
template <bool Stereo, bool Reverse>
static void render_grain(Grain& gr, i32* acc_l, i32* acc_r) {
    const i32 ch = Stereo ? 2 : 1;
    const i32 dir = Reverse ? -ch : ch;
    const opxy::i16* ptr = gr.ptr;
    u32 frac = gr.frac, phase = gr.phase;
    const u32 step = gr.step, inc = gr.phase_inc;
    const i32 gl = gr.gain_l, gr_ = gr.gain_r;
    u32 n = 64 - gr.delay;
    const bool ends = gr.left <= n;
    if (ends) n = gr.left;
    i32* al = acc_l + gr.delay;
    i32* ar = acc_r + gr.delay;
    for (u32 i = 0; i < n; ++i) {
        i32 a, b;
        if (Stereo) {
            a = (i32(ptr[0]) + ptr[1]) >> 1;
            b = (i32(ptr[dir]) + ptr[dir + 1]) >> 1;
        } else {
            a = ptr[0];
            b = ptr[dir];
        }
        const i32 f = i32(frac >> 1);  // Q15
        const i32 x = (mul16(a, 32767 - f) + mul16(b, f)) >> 15;
        const u32 wi = phase >> 21;
        const i32 w0 = kHann[wi];
        const i32 w = w0 + (mul16(kHann[wi + 1] - w0, i32((phase >> 11) & 1023)) >> 10);
        const i32 y = mul16(x, w) >> 15;  // Q15
        al[i] += mul16(y, gl) >> 3;       // Q27
        ar[i] += mul16(y, gr_) >> 3;
        frac += step;
        if (Reverse) ptr -= ch * i32(frac >> 16);
        else ptr += ch * i32(frac >> 16);
        frac &= 0xffffu;
        phase += inc;
    }
    if (ends) {
        gr.active = false;
        return;
    }
    gr.ptr = ptr;
    gr.frac = opxy::u16(frac);
    gr.phase = phase;
    gr.left = opxy::u16(gr.left - n);
    gr.delay = 0;
}

// Pad word (kit 013, drum page): position 0..15 in bits 0..3, size 0..15 in
// 4..7, density 0..7 in 8..10, spray 0..3 in 11..12, shimmer 0..3 in 13..14,
// freeze in bit 15. Every 16-bit word decodes to valid settings.
struct Pad {
    u32 position, size, density, spray, shimmer;
    bool freeze;
};
static const u32 kDefaultSize = 8, kDefaultDensity = 5, kDefaultSpray = 1;
// Grain length per Size step, in ms (about 20 to 500).
static constexpr opxy::u16 kSizeMs[16] = {20, 28, 40, 55, 75, 100, 130, 165, 200, 240, 280, 320, 360, 400, 450, 500};
// Each size step has a fixed Hann window. Short regions can shorten a grain.
struct WindowSteps {
    u32 phase[16]{};
    constexpr WindowSteps() {
        for (u32 i = 0; i < 16; ++i) phase[i] = 0xffffffffu / (kSizeMs[i] * 441u / 10u);
    }
};
static constexpr WindowSteps kWindowSteps{};
// Grains sounding at once per Density step, Q10, and 1/sqrt of it (Q15, a little hot).
static const opxy::u16 kDensity[8] = {2, 3, 4, 6, 8, 10, 12, 16};
static const opxy::u16 kDensityGain[8] = {26214, 21404, 18536, 15134, 13107, 11723, 10702, 9268};
// Spray per step: position scatter (Q10 of a quarter of the window), pitch
// scatter in cents, stereo width (of 128) and timing scatter (Q10).
static const opxy::u16 kSprayPos[4] = {0, 160, 520, 1023};
static const opxy::u16 kSprayCents[4] = {0, 9, 28, 90};
static const opxy::u16 kSprayPan[4] = {30, 80, 110, 128};
static const opxy::u16 kSprayTime[4] = {0, 300, 600, 1000};

Pad decode(opxy::PadSettings value) {
    Pad p;
    p.position = value & 15u;
    p.size = (value >> 4) & 15u;
    p.density = (value >> 8) & 7u;
    p.spray = (value >> 11) & 3u;
    p.shimmer = (value >> 13) & 3u;
    p.freeze = ((value >> 15) & 1u) != 0;
    return p;
}

opxy::PadSettings pack(const Pad& p) {
    const u32 v = (p.position > 15 ? 15 : p.position) | ((p.size > 15 ? 15 : p.size) << 4) |
                  ((p.density > 7 ? 7 : p.density) << 8) | ((p.spray > 3 ? 3 : p.spray) << 11) |
                  ((p.shimmer > 3 ? 3 : p.shimmer) << 13) | (p.freeze ? 1u << 15 : 0u);
    return opxy::PadSettings(v);
}

// Stock's live controls on the drum page are bipolar around Q31 half scale
// (pitch, start, end, play, reverse, position, size); volume is unity at full.
static u32 live_parameter(const i32* live, u32 index) {
    const u32 neutral = index == 7 ? 0x7fffffffu : 0x40000000u;
    return !live ? neutral : live[index] < 0 ? 0u : u32(live[index]);
}
// Signed offset of a bipolar live value, -span..span, rounded; one divide per block.
static i32 live_offset(u32 value, i32 span) {
    const i32 scaled = (i32(value >> 15) - 32768) * span;
    return scaled >= 0 ? (scaled + 16384) / 32768 : -((-scaled + 16384) / 32768);
}
static bool live_mode(u32 value, bool saved) {
    return value < 0x2aaaaaaau ? false : value >= 0x55555555u ? true : saved;
}
// value * fraction / 2^31 in 32-bit pieces; fraction 0x7fffffff leaves value.
static u32 live_scale(u32 value, u32 fraction) {
    if (fraction == 0x7fffffffu) return value;
    const u32 a = value & 65535u, b = value >> 16;
    const u32 c = fraction & 65535u, d = fraction >> 16;
    const u32 low = a * c;
    const u32 carry = b * c + (low >> 16);
    const u32 middle = (carry & 65535u) + a * d;
    const u32 high = b * d + (carry >> 16) + (middle >> 16);
    return (high << 1) | (middle >> 15 & 1u);
}
// A live start or end lock moves the saved marker toward either end, as stock does.
static u32 live_marker(u32 marker, u32 frames, u32 value) {
    if (marker > frames) marker = frames;
    if (value < 0x40000000u)
        return value ? marker - live_scale(marker, (0x40000000u - value) << 1) : 0;
    return marker + live_scale(frames - marker, value == 0x7fffffffu ? value : (value - 0x40000000u) << 1);
}
static u32 clamp_knob(i32 v) { return v < 0 ? 0u : v > 1023 ? 1023u : u32(v); }

void render_sample(Voice& voice, const opxy::SampleBlock& block) {
    const u32 channels = block.output_channels == 2 ? 2 : 1;
    const opxy::SampleView& s = voice.sample;
    const i32* p = block.parameters;
    u32 begin = live_marker(block.region.begin, s.frames, live_parameter(p, 1));
    u32 end = live_marker(block.region.end, s.frames, live_parameter(p, 2));
    if (end > s.frames) end = s.frames;
    if (s.frames == 0 || end < begin + 64 || !s.data) {
        for (u32 i = 0; i < 64 * channels; ++i) block.output[i] = 0;
        return;
    }
    const u32 length = end - begin;

    // Controls: the pad's saved settings, with the live position and size
    // locks (slots 5 and 6) as offsets of up to half the range.
    const Pad pad = decode(block.settings);
    const u32 position = clamp_knob(i32(pad.position * 68u) + live_offset(live_parameter(p, 5), 512));
    const u32 size_k = clamp_knob(i32(pad.size * 68u) + live_offset(live_parameter(p, 6), 512));
    const u32 spray = pad.spray;
    const bool freeze = pad.freeze;
    const bool reverse = live_mode(live_parameter(p, 4), block.region.reverse);

    // Read speed: the sample rate times the pad, live, track and drum-key
    // transposition, as Vocal Tune plays the drum page.
    const u32 rate_q16 = voice.rate_q16;
    const i32 cents = block.region.pitch_cents + live_offset(live_parameter(p, 0), 1200) +
                      block.track_transpose * 100 + block.drum_transpose * 100;
    u32 ratio = mul_q16(rate_q16 > kMaxRatio ? kMaxRatio : rate_q16, cents_ratio(cents));
    if (ratio > kMaxRatio) ratio = kMaxRatio;
    if (ratio < 0x400u) ratio = 0x400u;

    // Grain size: the Size step, moved by a live lock between steps.
    const u32 si = (size_k * 15u + 512u) >> 10;
    u32 size = kSizeMs[si] * 441u / 10u;
    if (size < 64) size = 64;
    const u32 overlap = kDensity[pad.density];
    const i32 gain = i32(kDensityGain[pad.density]);
    u32 interval = size / overlap;  // once per block
    if (interval < 16) interval = 16;

    // Playhead: a slow scan (a quarter of the source speed) stretches the
    // sample into a pad; Freeze holds it, so Position picks one moment.
    if (!freeze) {
        voice.head_frac += (rate_q16 >> 2) * 64;  // 64 frames per block, Q16
        const u32 moved = voice.head_frac >> 16;
        voice.head_frac &= 0xffffu;
        voice.head %= length;
        // Reverse scans the region backward as well as reading each grain backward.
        voice.head = reverse ? (voice.head + length - moved % length) % length : (voice.head + moved) % length;
    }
    u32 level = live_scale(block.region.level, live_parameter(p, 7));
    if (level > (2u << 27)) level = 2u << 27;
    i32 out_gain = i32(level >> 12);  // Q15, unity 32768
    if (out_gain > 65535) out_gain = 65535;
    const i32 spray_pos = kSprayPos[spray], spray_cents = kSprayCents[spray];
    const i32 spray_pan = kSprayPan[spray], spray_time = kSprayTime[spray];

    // Spawn the grains that start in this block; each remembers its offset.
    // On a note's first block (kit 030) the extra grains of a running cloud
    // start too, each `lead` of the way through its window.
    i32 t = voice.countdown;
    u32 lead = voice.primed ? 1u : overlap;
    if (lead > kGrains) lead = kGrains;
    voice.primed = 1;
    // All new grains share the same centre before the random offset.
    const u32 where = (t < 64 || lead > 1) ? (position * (length >> 10) + voice.head) % length : 0u;
    while (t < 64 || lead > 1) {
        const u32 ahead = t < 64 ? 0u : --lead;
        for (u32 g = 0; g < kGrains; ++g) {
            Grain& gr = voice.grain[g];
            if (gr.active) continue;
            // Pitch: spray detune, plus Shimmer's octave and fifth layers.
            i32 pc = (rand_bi(voice) * spray_cents) >> 10;
            const u32 pick = rand32(voice) >> 30;  // 0..3
            if (pad.shimmer == 1 && pick == 0) pc += 1200;
            else if (pad.shimmer == 2) pc += pick == 1 ? 1200 : pick == 2 ? 1900 : 0;
            else if (pad.shimmer == 3) pc += pick == 1 ? 1200 : pick == 2 ? -1200 : 0;
            u32 step = mul_q16(ratio, cents_ratio(pc));
            if (step > kMaxRatio) step = kMaxRatio;
            // This grain's length and read span (frames, rounding included);
            // shrink the grain until it fits the region.
            u32 gsize = size;
            u32 gspan = (mul_q16(step, gsize << 4) >> 4) + 2;
            if (gspan + 4 >= length) {
                gsize = div_q16(length - 6, step);
                if (gsize < 1) gsize = 1;
                gspan = (mul_q16(step, gsize << 4) >> 4) + 2;
            }
            // Forward reads at..at+gspan; reverse reads at+gspan down to at.
            const u32 range = length - gspan - 2;
            // Centre: position + playhead, plus position spray up to +-1/4 region.
            const i32 jitter = (rand_bi(voice) * spray_pos) >> 10;
            i32 at = i32(where) + i32(length >> 12) * jitter;
            while (at < 0) at += i32(length);
            while (at >= i32(length)) at -= i32(length);
            if (u32(at) > range) at = i32(range);
            gr.reverse = reverse;
            const u32 first = begin + u32(at) + (reverse ? gspan : 0);
            gr.ptr = s.data + first * (s.channels == 2 ? 2 : 1);
            gr.frac = 0;
            gr.step = step;
            gr.phase_inc = gsize == size ? kWindowSteps.phase[si] : 0xffffffffu / gsize;
            const u32 skip = ahead ? gsize * ahead / overlap : 0u;  // gsize < 2^16, ahead < 16
            gr.left = opxy::u16(gsize - skip);
            gr.phase = gr.phase_inc * skip;
            // Pan spray: equal power.
            i32 pan = 128 + ((rand_bi(voice) * spray_pan) >> 10);  // 0..256
            if (pan < 0) pan = 0;
            if (pan > 256) pan = 256;
            gr.gain_l = opxy::i16((kQuarterSine[256 - pan] * gain) >> 15);
            gr.gain_r = opxy::i16((kQuarterSine[pan] * gain) >> 15);
            if (channels == 1) gr.gain_l = gr.gain_r = opxy::i16(gain);
            gr.delay = ahead || t < 0 ? 0 : opxy::u8(t);
            gr.active = true;
            break;
        }
        if (ahead) continue;
        const i32 next = i32(interval) + ((i32(interval >> 1) * ((rand_bi(voice) * spray_time) >> 10)) >> 10);
        t += next < 16 ? 16 : next;
    }
    voice.countdown = t - 64;

    // Grains outer, samples inner: idle grains cost nothing.
    i32 acc_l[64], acc_r[64];
    for (u32 i = 0; i < 64; ++i) acc_l[i] = acc_r[i] = 0;
    for (u32 g = 0; g < kGrains; ++g) {
        Grain& gr = voice.grain[g];
        if (!gr.active) continue;
        if (s.channels == 2) {
            if (gr.reverse) render_grain<true, true>(gr, acc_l, acc_r);
            else render_grain<true, false>(gr, acc_l, acc_r);
        } else {
            if (gr.reverse) render_grain<false, true>(gr, acc_l, acc_r);
            else render_grain<false, false>(gr, acc_l, acc_r);
        }
    }

    // Q27 sums -> Q31, one full-scale grain at half scale.
    i32* out = block.output;
    for (u32 i = 0; i < 64; ++i) {
        i32 l = acc_l[i] >> 12, r = acc_r[i] >> 12;
        if (l > 32767) l = 32767;
        if (l < -32768) l = -32768;
        if (r > 32767) r = 32767;
        if (r < -32768) r = -32768;
        if (voice.fade < kFade) {  // kit 030: the 3 ms fade-in of a new note
            const i32 g = (out_gain * i32(voice.fade)) >> 7;
            ++voice.fade;
            l *= g;
            r *= g;
        } else {
            l *= out_gain;
            r *= out_gain;
        }
        if (l > (1 << 30)) l = 1 << 30;
        if (l < -(1 << 30)) l = -(1 << 30);
        if (r > (1 << 30)) r = 1 << 30;
        if (r < -(1 << 30)) r = -(1 << 30);
        if (channels == 2) {
            out[2 * i] = l;
            out[2 * i + 1] = r;
        } else {
            out[i] = (l >> 1) + (r >> 1);
        }
    }
}

opxy::PadSettings sample_defaults() {
    Pad p = {0, kDefaultSize, kDefaultDensity, kDefaultSpray, 0, false};
    return pack(p);
}

// A new file or recording starts at the defaults; replacing a pad's sample
// keeps the grain settings it had.
opxy::PadSettings sample_assign(const opxy::SampleAssignment& input) {
    return input.replacing ? input.previous : sample_defaults();
}

static u32 step(u32 value, i32 direction, u32 top) {
    if (direction > 0) return value < top ? value + 1 : top;
    if (direction < 0) return value > 0 ? value - 1 : 0;
    return value;
}

// Drum page (kit 013). Stock keeps encoder 1 (pad pitch, press resets),
// encoders 2 and 3 (start and end: the window the grains read), Shift
// encoder 1 (reverse) and the Shift encoder 4 turn (volume). No gesture needs
// a push and turn: a turn while held does the same as a plain turn.
//   Encoder 4 (knob 3): turn sets Position (16 steps); press toggles Freeze.
//   Shift encoder 2 (knob 1): turn sets Size (16 steps); press steps Spray 0..3.
//   Shift encoder 3 (knob 2): turn sets Density (8 steps); press steps Shimmer 0..3.
//   Shift encoder 4 press (knob 3): back to the lush defaults, keeping Freeze.
void drum_control(opxy::PadSettings& value, const opxy::DrumControl& event) {
    Pad p = decode(value);
    if (event.knob == 3 && !event.shifted) {
        if (event.pressed) p.freeze = !p.freeze;
        else p.position = step(p.position, event.direction, 15);
    } else if (event.knob == 1 && event.shifted) {
        if (event.pressed) p.spray = (p.spray + 1u) & 3u;
        else p.size = step(p.size, event.direction, 15);
    } else if (event.knob == 2 && event.shifted) {
        if (event.pressed) p.shimmer = (p.shimmer + 1u) & 3u;
        else p.density = step(p.density, event.direction, 7);
    } else if (event.knob == 3 && event.shifted && event.pressed) {
        const bool freeze = p.freeze;
        p = decode(sample_defaults());
        p.freeze = freeze;
    }
    value = pack(p);
}

static unsigned append(char* dest, unsigned n, const char* text) {
    while (*text && n < 15) dest[n++] = *text++;
    dest[n] = 0;
    return n;
}
static unsigned append_u(char* dest, unsigned n, u32 v) {
    char b[6];
    unsigned k = 0;
    do { b[k++] = char('0' + v % 10); v /= 10; } while (v && k < 6);
    while (k && n < 15) dest[n++] = b[--k];
    dest[n] = 0;
    return n;
}

// The Shift row's captions replace the pan row. Each is at most 8 characters
// so it renders cleanly under its knob, like the stock labels (kit 014):
// "Sz200 S1" for Shift encoder 2 (Size in ms, Spray step) and "D5 Sh0" for
// Shift encoder 3 (Density step, Shimmer step), with " F" when frozen.
void drum_panel(opxy::PadSettings value, const opxy::SampleRegion& saved, const opxy::i32* live,
                opxy::DrumPanel& panel) {
    const Pad p = decode(value);
    unsigned n = append(panel.shifted[0], 0, "Sz");
    n = append_u(panel.shifted[0], n, kSizeMs[p.size]);
    n = append(panel.shifted[0], n, " S");
    append_u(panel.shifted[0], n, p.spray);
    n = append(panel.shifted[1], 0, "D");
    n = append_u(panel.shifted[1], n, p.density);
    n = append(panel.shifted[1], n, " Sh");
    n = append_u(panel.shifted[1], n, p.shimmer);
    if (p.freeze) append(panel.shifted[1], n, " F");
    panel.pitch_cents = live_offset(live_parameter(live, 0), 1200);
    // Grains keep running for as long as the key is held.
    panel.repeat = true;
    panel.reverse = live_mode(live_parameter(live, 4), saved.reverse);
    panel.level = live_parameter(live, 7);
}
}
