#include "vocal.hpp"
#include <opxy/sample_engine.hpp>

namespace vocaltune {
struct Voice {
    Engine engine;
    opxy::SampleView sample;
    opxy::u32 restart;
};

// Pad word, 16 bits. Kit 006 words carry the tag 0b111 in bits 13..15 and a
// mixed-radix index below it:
//   index = ((((key * 3 + scale) * 4 + feel) * 3 + voices) * 3 + mode) * 5 + formant
//   key 0..11, scale 0..2 (major, minor, chromatic), feel 0..3 (open, subtle,
//   medium, hard), voices 0..2, mode 0..2 (key, oneshot, loop), formant preset 0..4.
// The largest index is 6479, below 8192. A legacy word (kit 005 and earlier:
// key 0..3, scale 4..6, amount 7..10, formant 11..15 with formant <= 24) can
// never carry 0b111 in bits 13..15, so it still decodes as before.
const unsigned kAmountFull = 15;
const unsigned kFormantCenter = 12;
const unsigned kDefaultAmount = 12;
const opxy::u32 kTag = 0xe000u;
const unsigned kScales = 3;
const unsigned kFormants = 5;
enum { kModeKey = 0, kModeOneshot = 1, kModeLoop = 2 };
// Formant presets in semitones, in press order.
static const opxy::i32 kFormantSemis[kFormants] = {0, 3, 6, -6, -3};
// The three pad scales on Vocal Tune's internal masks: major, natural minor, chromatic.
static const unsigned kScaleInternal[kScales] = {0, 1, 6};

struct Tune {
    unsigned key;
    unsigned scale;
    unsigned feel;
    unsigned voices;
    unsigned mode;
    unsigned formant;
    unsigned freeze; // kit 021: 1 plays the frozen render when it matches, 0 always live
};

// Legacy view, kept for old projects and the host test's word builder.
struct PadTune {
    unsigned key;
    unsigned scale;
    unsigned amount;
    unsigned formant;
};

static unsigned clamp_u(unsigned value, unsigned limit) {
    return value > limit ? limit : value;
}

opxy::PadSettings pack_pad(unsigned key, unsigned scale, unsigned amount, unsigned formant) {
    key = clamp_u(key, 11);
    scale = clamp_u(scale, 7);
    amount = clamp_u(amount, kAmountFull);
    formant = clamp_u(formant, 24);
    return opxy::PadSettings(key | (scale << 4) | (amount << 7) | (formant << 11));
}

PadTune pad_tune(opxy::PadSettings value) {
    PadTune t;
    t.key = clamp_u(value & 15u, 11);
    t.scale = (value >> 4) & 7u;
    t.amount = (value >> 7) & 15u;
    t.formant = clamp_u((value >> 11) & 31u, 24);
    return t;
}

// Legacy amount nibble: feel 0..3 and voices 0, 1 or 2.
static const unsigned kCodeFeel[16] = {0, 0, 1, 2, 3, 1, 0, 1, 2, 3, 2, 3, 3, 3, 3, 3};
static const unsigned kCodeVoices[16] = {0, 1, 1, 1, 1, 0, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0};
// Legacy scales 0..7 (major, natural min, harmonic min, pentatonic, dorian,
// mixolydian, chromatic, whole tone) onto the three kept scales.
static const unsigned kLegacyScale[8] = {0, 1, 1, 0, 1, 0, 2, 2};

unsigned pad_feel(unsigned amount) { return kCodeFeel[amount & 15u]; }
unsigned pad_voices(unsigned amount) { return kCodeVoices[amount & 15u]; }

static unsigned tune_index(const Tune& t) {
    return ((((clamp_u(t.key, 11) * 3 + clamp_u(t.scale, 2)) * 4 + clamp_u(t.feel, 3)) * 3 +
             clamp_u(t.voices, 2)) * 3 + clamp_u(t.mode, 2)) * kFormants + clamp_u(t.formant, 4);
}

// Kit 021: freeze off keeps the same index in another layout. The low
// nibble is 12 + (index & 3), which no legacy word uses (its key nibble is
// 0..11), and bits 4..15 hold index >> 2 (at most 1619), so bits 13..15 are
// never the kit 006 tag.
const opxy::u32 kLiveNibble = 12u;

opxy::PadSettings pack_tune(const Tune& t) {
    const unsigned index = tune_index(t);
    if (!t.freeze) return opxy::PadSettings(kLiveNibble + (index & 3u) + ((index >> 2) << 4));
    return opxy::PadSettings(kTag | index);
}

// The settings a frozen render belongs to: the pad's tune with play mode 0,
// since the mode does not change the frozen sound.
static opxy::u32 freeze_key(Tune t) {
    t.mode = 0;
    t.freeze = 1;
    return pack_tune(t);
}

static unsigned nearest_formant(opxy::i32 semis) {
    unsigned best = 0;
    opxy::i32 best_d = 100;
    for (unsigned i = 0; i < kFormants; ++i) {
        opxy::i32 d = semis - kFormantSemis[i];
        if (d < 0) d = -d;
        if (d < best_d) { best_d = d; best = i; }
    }
    return best;
}

Tune decode(opxy::PadSettings value) {
    Tune t;
    t.freeze = 1;
    const bool live_word = (value & kTag) != kTag && (value & 15u) >= kLiveNibble;
    if ((value & kTag) == kTag || live_word) {
        unsigned index = live_word ? ((value & 15u) - kLiveNibble) + (((value >> 4) & 0xfffu) << 2) : (value & 0x1fffu);
        if (live_word) t.freeze = 0;
        if (index > 6479u) index = 6479u;
        t.formant = index % kFormants; index /= kFormants;
        t.mode = index % 3; index /= 3;
        t.voices = index % 3; index /= 3;
        t.feel = index % 4; index /= 4;
        t.scale = index % 3; index /= 3;
        t.key = index;
        return t;
    }
    const PadTune old = pad_tune(value);
    t.key = old.key;
    t.scale = kLegacyScale[old.scale];
    t.feel = pad_feel(old.amount);
    t.voices = pad_voices(old.amount);
    t.mode = kModeOneshot;
    t.formant = nearest_formant(opxy::i32(old.formant) - opxy::i32(kFormantCenter));
    return t;
}

// Feel strengths on the correction's amount scale.
static const opxy::u32 kFeelAmount[4] = {0u, 10922u, 21844u, 32767u};

// Stock's live controls are bipolar around Q31 half-scale; volume is unity at full scale.
static opxy::u32 live_parameter(const opxy::i32* live, unsigned index) {
    const opxy::u32 neutral = index == 7 ? 0x7fffffffu : 0x40000000u;
    return !live ? neutral : live[index] < 0 ? 0u : opxy::u32(live[index]);
}
static int live_offset(opxy::u32 value, int span) {
    const int scaled = (int(value >> 15) - 32768) * span;
    return scaled >= 0 ? (scaled + 16384) / 32768 : -((-scaled + 16384) / 32768);
}
static bool live_mode(opxy::u32 value, bool saved) {
    return value < 0x2aaaaaaau ? false : value >= 0x55555555u ? true : saved;
}
static opxy::u32 live_scale(opxy::u32 value, opxy::u32 fraction) {
    if (fraction == 0x7fffffffu) return value;
    const opxy::u32 a = value & 65535u, b = value >> 16;
    const opxy::u32 c = fraction & 65535u, d = fraction >> 16;
    const opxy::u32 low = a * c;
    const opxy::u32 carry = b * c + (low >> 16);
    const opxy::u32 middle = (carry & 65535u) + a * d;
    const opxy::u32 high = b * d + (carry >> 16) + (middle >> 16);
    return (high << 1) | (middle >> 15 & 1u);
}
static opxy::u32 live_marker(opxy::u32 marker, opxy::u32 frames, opxy::u32 value) {
    if (marker > frames) marker = frames;
    if (value < 0x40000000u)
        return value ? marker - live_scale(marker, (0x40000000u - value) << 1) : 0;
    return marker + live_scale(frames - marker, value == 0x7fffffffu ? value : (value - 0x40000000u) << 1);
}
// Live play slot: loop, pad, play. The middle third keeps the pad's mode.
static unsigned live_play(const opxy::i32* live, unsigned saved) {
    const opxy::u32 v = live_parameter(live, 3);
    return v < 0x2aaaaaaau ? unsigned(kModeLoop) : v >= 0x55555555u ? (saved == kModeLoop ? unsigned(kModeOneshot) : saved) : saved;
}

static Params params_from_tune(const Tune& t, const opxy::i32* live) {
    Params c;
    c.key = t.key;
    c.scale = kScaleInternal[t.scale];
    c.amount_q15 = kFeelAmount[t.feel];
    c.formant_cents = kFormantSemis[t.formant] * 100 + live_offset(live_parameter(live, 5), 1200);
    // Live tune mix, 0 dry to 1 fully tuned. Without live parameters it is fully tuned.
    c.mix_q15 = live ? (live_parameter(live, 6) >> 16) : 32767u;
    c.trans_cents = 0;
    c.range_cents = 600;
    c.level_q15 = 32767u;
    c.voices = t.voices;
    c.loop = live_play(live, t.mode) == kModeLoop ? 1u : 0u;
    return c;
}

static int wrap_count(int value, int delta, int count) {
    int m = value + delta;
    int r = m % count;
    if (r < 0) r += count;
    return r;
}

static int step_of(opxy::i32 direction) {
    if (direction > 0) return 1;
    if (direction < 0) return -1;
    return 0;
}

void initialize(Voice& voice, const opxy::SampleView& sample) {
    engine_clear(voice.engine);
    voice.sample = sample;
    voice.restart = 1;
}

void start(Voice& voice) { voice.restart = 1; }

void render_sample(Voice& voice, const opxy::SampleBlock& block) {
    const opxy::u32 frames = voice.sample.frames;
    // Kit 006: the live start, end, play, reverse and volume slots apply here as
    // stock's drum page and parameter locks expect (the Timestretch layout).
    opxy::u32 begin = live_marker(block.region.begin, frames, live_parameter(block.parameters, 1));
    opxy::u32 end = live_marker(block.region.end, frames, live_parameter(block.parameters, 2));
    const bool reverse = live_mode(live_parameter(block.parameters, 4), block.region.reverse);
    const opxy::u32 rev = reverse ? 1u : 0u;
    if (voice.restart) {
        engine_start(voice.engine, begin, end, reverse);
        voice.restart = 0;
    } else {
        voice.engine.begin = begin;
        voice.engine.end = end;
        // A reverse toggle keeps the playhead. A start or end that moves past
        // the playhead pulls it inside the new trim instead of going silent.
        // Either way the mark chain restarts at this frame.
        bool rebase = rev != voice.engine.reverse;
        if (end > begin + 1 && !voice.engine.finished) {
            if (voice.engine.frame < begin) { voice.engine.frame = begin; voice.engine.frac_q16 = 0; rebase = true; }
            if (voice.engine.frame >= end) { voice.engine.frame = end - 1; voice.engine.frac_q16 = 0; rebase = true; }
        }
        if (rebase) {
            voice.engine.reverse = rev;
            engine_rebase(voice.engine);
        }
    }
    const Tune t = decode(block.settings);
    const Params params = params_from_tune(t, block.parameters);
    const opxy::u32* track = 0;
    opxy::u32 hops = 0;
    if (block.analysis && block.analysis->words && block.analysis->word_count > kHeader &&
        block.analysis->words[0] == kMagic && block.analysis->words[1] == voice.sample.frames &&
        block.analysis->words[4] == kHop) {
        hops = block.analysis->words[5];
        if (kHeader + hops <= block.analysis->word_count) track = block.analysis->words;
        else hops = 0;
    }
    opxy::i32 transpose = block.region.pitch_cents + live_offset(live_parameter(block.parameters, 0), 1200) +
                          block.track_transpose * 100 + block.drum_transpose * 100;
    const opxy::u32 level = live_scale(block.region.level, live_parameter(block.parameters, 7));
    Engine& e = voice.engine;
    // Kit 025d freeze. The analysis carries one frozen render after the
    // pitch words (vocal.hpp): rendered on the file worker when the sample
    // loads, and again in small steps on the GUI frame hook whenever the
    // pad's settings or live formant and tune mix change. Audio never
    // renders it: with freeze on, a note plays the render when it matches,
    // else plays live.
    const opxy::u32* head = 0;
    opxy::u32 len = 0;
    if (track) {
        const opxy::u32 at = kHeader + hops;
        if (block.analysis->word_count >= at + kFreezeHeader && block.analysis->words[at] == kFreezeMagic) {
            len = block.analysis->words[at + 5];
            if (block.analysis->word_count >= at + kFreezeHeader + (len + 1u) / 2u) head = block.analysis->words + at;
        }
    }
    const opxy::u32 rate = voice.sample.rate ? voice.sample.rate : 44100u;
    const bool inside = end <= voice.sample.frames && end > begin;
    const opxy::u32 b_idx = output_index(begin, rate);
    opxy::u32 e_idx = inside ? output_index(end, rate) : 0u;
    if (e_idx > len) e_idx = len;
    // A transpose (track, pad pitch, live pitch or a page 7 octave) plays
    // live: the formant-correct shift keeps the timing (README tradeoff).
    const bool can_shift = transpose == 0;
    const volatile opxy::u32* vh = head;
    // Kit 025d: the render also holds the live formant and tune mix it was
    // made with (from the drum page). A small rounding difference between the
    // GUI and audio copies of those knobs still counts as a match.
    bool covered = head && vh[2] == kFreezeValid && vh[1] == freeze_key(t) && inside && vh[8] <= b_idx &&
                   e_idx <= vh[3];
    if (covered) {
        const opxy::i32 df = opxy::i32(vh[6]) - params.formant_cents;
        const opxy::i32 dm = opxy::i32(vh[7]) - opxy::i32(params.mix_q15 >> 8);
        covered = df >= -6 && df <= 6 && dm >= -2 && dm <= 2;
    }
    // A note that started live stays live to its end (no switch mid-note);
    // the next note plays the render.
    if (t.freeze && covered && !reverse && can_shift && (e.frz_mode || e.out_q8 == 0)) {
        if (!e.frz_mode) {
            e.frz_m = output_index(e.frame, rate);
            e.frz_mode = 1;
        }
        frozen_render(e, voice.sample, reinterpret_cast<const opxy::i16*>(head + kFreezeHeader), head[8], head[3],
                      params, level, block.output);
        return;
    }
    if (e.frz_mode) {
        e.frz_mode = 0;
        engine_rebase(e);
        e.ramp_q15 = 0;
    }
    engine_render(e, voice.sample, track, hops, params, transpose, level, block.output, 0, 0);
}

opxy::PadSettings sample_defaults() {
    Tune t = {0, 0, 3, 0, kModeOneshot, 0, 0};  // kit 025b: Live until K4
    return pack_tune(t);
}

// Prepare freezes each assigned sample with its own pad's settings
// (kit 025: a table keyed by the sample's length and rate).
extern "C" opxy::u32 sdk_sample_gui_frames __attribute__((weak));
static opxy::u32 gui_frames() { return &sdk_sample_gui_frames ? sdk_sample_gui_frames : 0u; }
static opxy::u32 g_toggles, g_ticks, g_paints;

// live: the drum page's live knobs (formant offset and tune mix count), or
// null for the saved pad alone at full mix.
static void post_freeze_request(opxy::PadSettings value, opxy::u32 frames, opxy::u32 rate, const opxy::i32* live) {
    const Tune t = decode(value);
    FreezeRequest r;
    r.valid = 1;
    r.key = freeze_key(t);
    r.params = params_from_tune(t, live);
    r.params.loop = 0;
    r.frames = frames;
    r.rate = rate;
    r.want = t.freeze;
    post_request(r);
}

// A new file or a finished recording starts at the defaults.
// Replacing a pad keeps the settings it already had.
opxy::PadSettings sample_assign(const opxy::SampleAssignment& input) {
    const opxy::PadSettings value = input.replacing ? input.previous : sample_defaults();
    post_freeze_request(value, input.frames, input.rate ? input.rate : 44100u, 0);
    return value;
}

// Drum page (kit 006):
//   Encoder 2 (knob 1): turn moves the start (stock). Kit 025d: a plain
//     press toggles freeze; the state shows in the middle of the page.
//   Shift encoder 2 (knob 1): turn picks the key. Press cycles strength open, subtle, medium, hard.
//   Shift encoder 3 (knob 2): turn picks major, minor, chromatic. Press cycles harmony 0, 1, 2.
//   Encoder 4 (knob 3): turn cycles play mode key, oneshot, loop. Kit 025e:
//     a plain press toggles freeze (the plain K4 press reached the machine
//     on hardware in kits 025b and 025c; the plain K2 press did not in 025d).
//   Shift encoder 1 press (knob 0), kit 025g: toggles freeze.
//   Shift encoder 4 press (knob 3): cycles the formant presets. Its turn stays stock volume.
void drum_control(opxy::PadSettings& value, const opxy::DrumControl& event) {
    Tune t = decode(value);
    const int fine = step_of(event.direction);
    if (event.knob == 0 && event.shifted) {
        // Kit 025g: Shift K1 press toggles freeze (Shift presses are proven
        // to arrive on hardware). Its turn stays unbound here.
        if (event.pressed) { t.freeze = t.freeze ? 0u : 1u; ++g_toggles; }
    } else if (event.knob == 1 && event.shifted) {
        if (event.pressed) t.feel = (t.feel + 1u) & 3u;
        else if (fine) t.key = unsigned(wrap_count(int(t.key), fine, 12));
    } else if (event.knob == 1) {
        if (event.pressed) { t.freeze = t.freeze ? 0u : 1u; ++g_toggles; }
    } else if (event.knob == 2 && event.shifted) {
        if (event.pressed) t.voices = t.voices >= 2 ? 0u : t.voices + 1u;
        else if (fine) t.scale = unsigned(wrap_count(int(t.scale), fine, int(kScales)));
    } else if (event.knob == 3 && event.shifted) {
        if (event.pressed) t.formant = (t.formant + 1u) % kFormants;
    } else if (event.knob == 3) {
        if (event.pressed) { t.freeze = t.freeze ? 0u : 1u; ++g_toggles; }
        else if (fine) t.mode = unsigned(wrap_count(int(t.mode), fine, 3));
    }
    value = pack_tune(t);
    // The drum page posts the new settings, with its live knobs, on its
    // next paint; the GUI frame hook then renders them.
}

static unsigned append(char* dest, unsigned n, const char* text) {
    while (*text && n < 15) dest[n++] = *text++;
    dest[n] = 0;
    return n;
}

// Freeze state for the main caption (kit 026): Live, Frz NN% (waiting for
// analysis shows Frz 0%, rendering on the GUI frame hook counts up), Frozen,
// Error (no room to freeze, so it plays live, or freeze is on but nothing
// moved for about 600 paints).
static void freeze_state(const Tune& t, const FreezeRequest& want, char* state) {
    const opxy::u32 tag = freeze_tag(want.params);
    const char* word = "Live";
    unsigned k = 0;
    if (t.freeze) {
        const opxy::u32 frames = gui_frames();
        const FrozenInfo* f = frames ? find_info(frames) : 0;
        const opxy::u32 st = f ? f->state : kInfoNone;
        const bool mine = f && f->key == want.key && f->tag == tag;
        word = "Frz 0%";
        // Error: freeze is on but nothing moved for about 10 s of paints
        // (no sample frames from the SDK, no analysis, or a render that
        // stopped advancing). Any progress clears it.
        static opxy::u32 last_mark, still;
        const opxy::u32 mark = (st << 8) ^ (f ? f->percent : 0xffu) ^ (frames << 12);
        const bool settled = st == kInfoFull || (st == kInfoFrozen && mine);
        if (settled || mark != last_mark) still = 0;
        else if (still < 600u) ++still;
        last_mark = mark;
        if (st == kInfoFull) word = "Error";
        else if (st == kInfoFrozen && mine) word = "Frozen";
        else if (still >= 600u) word = "Error";
        else if (st != kInfoNone) {
            // Rendering, or stale (the next frame starts the new render).
            opxy::u32 pc = st == kInfoRendering && mine ? f->percent : 0u;
            if (pc > 99u) pc = 99u;
            state[k++] = 'F'; state[k++] = 'r'; state[k++] = 'z'; state[k++] = ' ';
            if (pc >= 10u) state[k++] = char('0' + pc / 10u);
            state[k++] = char('0' + pc % 10u);
            state[k++] = '%';
            state[k] = 0;
            return;
        }
    }
    while (word[k]) { state[k] = word[k]; ++k; }
    state[k] = 0;
}

void drum_panel(opxy::PadSettings value, const opxy::SampleRegion& saved, const opxy::i32* live,
                opxy::DrumPanel& panel) {
    const Tune t = decode(value);
    static const char* notes[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static const char* scales[kScales] = {"Major", "Minor", "Chrom"};
    static const char* feels[4] = {"Open", "Subtle", "Medium", "Hard"};
    static const char* voices[3] = {"", " +1", " +2"};
    static const char* formants[kFormants] = {"", " F+3", " F+6", " F-6", " F-3"};
    // Kit 025d: every paint posts this pad's settings with the live formant
    // and tune mix, so the GUI frame hook keeps its freeze current.
    const opxy::u32 frames = gui_frames();
    if (frames) post_freeze_request(value, frames, 0, live);
    FreezeRequest want;
    want.key = freeze_key(t);
    want.params = params_from_tune(t, live);
    char state[8];
    freeze_state(t, want, state);
    // Kit 026 main caption: the clean freeze state (Live, Frz NN%, Frozen,
    // Error), at most 8 characters.
    ++g_paints;
    append(panel.main, 0, state);
    unsigned n = append(panel.shifted[0], 0, state);
    n = append(panel.shifted[0], n, " ");
    n = append(panel.shifted[0], n, notes[t.key]);
    n = append(panel.shifted[0], n, " ");
    append(panel.shifted[0], n, feels[t.feel]);
    n = append(panel.shifted[1], 0, scales[t.scale]);
    n = append(panel.shifted[1], n, voices[t.voices]);
    append(panel.shifted[1], n, formants[t.formant]);
    panel.pitch_cents = live_offset(live_parameter(live, 0), 1200);
    panel.repeat = live_play(live, t.mode) == kModeLoop;
    panel.reverse = live_mode(live_parameter(live, 4), saved.reverse);
    panel.level = live_parameter(live, 7);
}
}

// Kit 025d: the SDK calls this once per GUI frame for one ready analysis
// (sample_cache.cpp); it renders a few blocks of a pending freeze.
extern "C" opxy::u32 sdk_sample_analysis_gui(opxy::u32, const opxy::SampleView* sample, opxy::u32* words,
                                             opxy::u32 count) {
    ++vocaltune::g_ticks;
    return sample ? vocaltune::gui_freeze_step(*sample, words, count) : 0u;
}
