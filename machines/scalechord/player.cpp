#include <opxy/player.hpp>

// Scale & Chord note player for the OP-XY.
//
// The note-player interface is Open-XY, MIT, copyright the Open-XY
// contributors (etcetc000), pull request 62, branch firmware/native-players
// at 582e5939. This machine is original code under the same MIT license,
// copyright 2026 Open-XY contributors. See LICENSE.
//
// press is allocation-free. State is a few words. The sequencer records the
// pressed note, and press builds the sounding tones again on playback, so a
// saved pattern depends only on that note and the saved parameters.
namespace scalechord {
using opxy::i32;
using opxy::u8;
using opxy::u32;
using opxy::player::Controls;
using opxy::player::Display;
using opxy::player::Plan;

enum Mode { kScale = 0, kChord = 1, kOff = 2 };
enum Variation { kTriad = 0, kDrop = 1, kSeventh = 2, kSus2 = 3, kSus4 = 4, kLow3 = 5, kAdd9 = 6, kVariations = 7 };
enum { kScales = 7, kDegrees = 7 };

// Zeroed when the player is selected. Not saved with the project.
// variation[] is the shape of each scale degree. A packed copy of that table
// can also ride in the low bits of the Key and Mode words; see pack_variations.
struct State {
    i32 last_variation;  // last Variation step, 0..6, not the raw word
    u8 variation[kDegrees];
    u8 ready;
    u8 has_last;
    u8 last_degree;
    u8 last_note;
};
static_assert(sizeof(State) <= opxy::player::state_bytes, "Player state exceeds the SDK state area");
static_assert(alignof(State) <= opxy::player::state_alignment, "Player state alignment exceeds the SDK state area");

bool unpack_variations(i32 key_word, i32 mode_word, u8 variations[kDegrees]);

namespace {
struct Scale {
    u8 count;
    u8 pc[kDegrees];
};

// Intervals above the key, in semitones.
const Scale kScaleTable[kScales] = {
    {7, {0, 2, 4, 5, 7, 9, 11}},
    {7, {0, 2, 3, 5, 7, 8, 10}},
    {7, {0, 2, 3, 5, 7, 9, 10}},
    {7, {0, 2, 4, 5, 7, 9, 10}},
    {7, {0, 2, 3, 5, 7, 8, 11}},
    {5, {0, 2, 4, 7, 9, 0, 0}},
    {5, {0, 3, 5, 7, 10, 0, 0}},
};

const char* const kKeyName[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char* const kScaleLine[kScales] = {"major", "minor", "dorian", "mixolyd", "harm min", "pent maj", "pent min"};
const char* const kScaleHeader[kScales] = {"major", "minor", "dorian", "mixo", "hrm min", "pnt maj", "pnt min"};
const char* const kModeName[3] = {"scale", "chord", "off"};
const char* const kVariationName[kVariations] = {"triad", "drop", "7th", "sus2", "sus4", "low 3", "add9"};

// 11-bit marker in the Mode word. Stock step values do not set it.
const u32 kPackSignature = 0x5A5;

// Q31 0..1 to 0..count-1, as kit 031's SDK control_step did (SDK 1.10 dropped it
// from player.hpp; its players step declared enums themselves). The low 16 bits
// do not change the result.
u32 steps(i32 value, u32 count) {
    if (count <= 1u) return 0;
    const u32 v = value < 0 ? 0u : static_cast<u32>(value) >> 16;
    const u32 step = (v * count) >> 15;
    return step < count ? step : count - 1u;
}

// Encoder 3 is stock's continuous encoder, so seven scales spread over its
// whole travel took a lot of turning. The scale list now repeats three times
// across the travel: each option needs a third of the old rotation, and every
// option is still reachable from anywhere.
const u32 kScaleLaps = 3;
u32 scale_step(i32 value) { return steps(value, kScales * kScaleLaps) % kScales; }

// Velocity as MIDI 1..127. Live and sequenced note-ons should pass 0..127;
// a wider scale (8-bit, 16-bit or Q31) is folded down instead of being
// clamped to 127, which would flatten every chord tone to full velocity.
u32 midi_velocity(u32 velocity) {
    if (velocity > 0xffffu) velocity >>= 24;
    else if (velocity > 0xffu) velocity >>= 9;
    else if (velocity > 127u) velocity >>= 1;
    return velocity ? velocity : 1u;
}

u32 pack_bits(const u8 variations[kDegrees]) {
    u32 bits = 0;
    for (u32 i = 0; i < kDegrees; ++i) bits |= static_cast<u32>(variations[i] & 7u) << (3u * i);
    return bits;
}

int snap_up(int note, int key, const Scale& scale) {
    if (note < 0 || note > 127) return -1;
    const int pc = note % 12;
    for (int up = 0; up < 12; ++up) {
        const int rel = (pc + up - key + 12) % 12;
        for (int i = 0; i < scale.count; ++i) {
            if (scale.pc[i] != rel) continue;
            const int out = note + up;
            return out <= 127 ? out : -1;
        }
    }
    return -1;
}

int degree_of(int note, int key, const Scale& scale) {
    const int rel = (note % 12 - key + 12) % 12;
    for (int i = 0; i < scale.count; ++i)
        if (scale.pc[i] == rel) return i;
    return 0;
}

// MIDI pitch `steps_up` scale degrees above the snapped root. Each step rises.
int pitch_at(int root, int degree, int steps_up, const Scale& scale) {
    int pitch = root;
    int deg = degree;
    const int n = scale.count;
    for (int i = 0; i < steps_up; ++i) {
        const int next = deg + 1 < n ? deg + 1 : 0;
        int interval = static_cast<int>(scale.pc[next]) - static_cast<int>(scale.pc[deg]);
        if (interval <= 0) interval += 12;
        pitch += interval;
        deg = next;
    }
    return pitch;
}

void add_tone(i32* notes, u32& count, int pitch) {
    if (pitch < 0 || pitch > 127) return;
    for (u32 i = 0; i < count; ++i)
        if (notes[i] == pitch) return;
    if (count < opxy::player::max_tones) notes[count++] = pitch;
}

void sort_tones(i32* notes, u32 count) {
    for (u32 i = 1; i < count; ++i)
        for (u32 j = i; j > 0 && notes[j - 1] > notes[j]; --j) {
            const i32 swap = notes[j];
            notes[j] = notes[j - 1];
            notes[j - 1] = swap;
        }
}

u32 build_chord(int root, int degree, int variation, const Scale& scale, i32* out) {
    if (degree < 0 || degree >= scale.count || variation < 0 || variation >= kVariations) return 0;
    i32 raw[opxy::player::max_tones];
    u32 count = 0;
    const int third = variation == kSus2 ? 1 : variation == kSus4 ? 3 : 2;
    add_tone(raw, count, root);
    int third_pitch = pitch_at(root, degree, third, scale);
    if (variation == kLow3) third_pitch -= 1;
    add_tone(raw, count, third_pitch);
    // Drop: the fifth (the triad's top note) one octave down, under the root.
    add_tone(raw, count, pitch_at(root, degree, 4, scale) - (variation == kDrop ? 12 : 0));
    if (variation == kSeventh) add_tone(raw, count, pitch_at(root, degree, 6, scale));
    if (variation == kAdd9) add_tone(raw, count, pitch_at(root, degree, 1, scale) + 12);
    sort_tones(raw, count);
    for (u32 i = 0; i < count; ++i) out[i] = raw[i];
    return count;
}

struct Text {
    char* out;
    u32 size;
    u32 length;
    Text& add(const char* s) {
        while (*s && length + 1 < size) out[length++] = *s++;
        out[length] = 0;
        return *this;
    }
};
template <u32 N> Text text(char (&out)[N]) {
    out[0] = 0;
    return Text{out, N, 0};
}
Text text_buf(char* out, u32 size) {
    out[0] = 0;
    return Text{out, size, 0};
}

const char* triad_quality(int third, int fifth) {
    if (third == 4 && fifth == 7) return "maj";
    if (third == 3 && fifth == 7) return "min";
    if (third == 3 && fifth == 6) return "dim";
    if (third == 4 && fifth == 8) return "aug";
    if (third == 4 && fifth == 9) return "6";
    if (third == 2 && fifth == 7) return "sus2";
    if (third == 5 && fifth == 7) return "sus4";
    return "ch";
}

void chord_name(char* out, u32 size, int root_pc, int variation, int third, int fifth, int seventh) {
    Text line = text_buf(out, size);
    line.add(kKeyName[(root_pc % 12 + 12) % 12]).add(" ");
    if (variation == kSus2) {
        line.add("sus2");
        return;
    }
    if (variation == kSus4) {
        line.add("sus4");
        return;
    }
    if (variation == kSeventh) {
        if (third == 3 && fifth == 6 && seventh == 10) line.add("m7b5");
        else if (third == 3 && fifth == 6 && seventh == 9) line.add("dim7");
        else if (third == 3 && fifth == 7 && seventh == 11) line.add("minmaj7");
        else if (third == 3 && fifth == 7 && seventh == 10) line.add("min7");
        else if (third == 4 && fifth == 7 && seventh == 11) line.add("maj7");
        else if (third == 4 && fifth == 7 && seventh == 10) line.add("7");
        else line.add(triad_quality(third, fifth)).add("7");
        return;
    }
    const char* quality = triad_quality(third, fifth);
    if (variation == kAdd9) {
        if (third == 4 && fifth == 7) line.add("add9");
        else line.add(quality).add(" add9");
        return;
    }
    line.add(quality);
    if (variation == kDrop) line.add(" drop");
}

void intervals_of(int root, int degree, int variation, const Scale& scale, int& third, int& fifth, int& seventh) {
    const int which = variation == kSus2 ? 1 : variation == kSus4 ? 3 : 2;
    third = pitch_at(root, degree, which, scale) - root;
    if (variation == kLow3) third -= 1;
    fifth = pitch_at(root, degree, 4, scale) - root;
    seventh = variation == kSeventh ? pitch_at(root, degree, 6, scale) - root : 0;
}

void fill_plan(Plan& plan, const i32* pitches, u32 count, u32 velocity) {
    const u32 midi = midi_velocity(velocity);
    const u8 level = static_cast<u8>(midi > 127u ? 127u : midi);
    plan.count = count;
    for (u32 i = 0; i < count; ++i) {
        plan.tones[i].pitch = static_cast<u8>(pitches[i]);
        plan.tones[i].velocity = level;
        plan.tones[i].delay = 0;
    }
}

// The knob edit lands on the degree that was already current. The note this
// call is about to play is applied after that, so a turn belongs to the
// previous degree. The first call after State is cleared loads the table
// from a packed word when the signature is present, otherwise from the knob.
void commit(State& state, const Controls& controls) {
    const u8 knob = static_cast<u8>(steps(controls.value[3], kVariations));
    if (!state.ready) {
        state.ready = 1;
        state.last_variation = knob;
        if (!unpack_variations(controls.value[0], controls.value[1], state.variation)) {
            for (u32 i = 0; i < kDegrees; ++i) state.variation[i] = knob;
        }
        return;
    }
    if (knob == static_cast<u8>(state.last_variation)) return;
    state.last_variation = knob;
    if (state.has_last && state.last_degree < kDegrees) state.variation[state.last_degree] = knob;
    else
        for (u32 i = 0; i < kDegrees; ++i) state.variation[i] = knob;
}

u32 lit_mask(const Scale& scale) {
    u32 mask = 0;
    for (u32 octave = 0; octave < 2; ++octave)
        for (u32 i = 0; i < scale.count; ++i) mask |= 1u << (octave * 12u + scale.pc[i]);
    return mask;
}
}

// 7 degrees x 3 bits. Degree 0 is the low 3 bits. Bits 0..15 go in the Key
// word and bits 16..20 go in the Mode word, under an 11-bit signature.
// steps() reads bit 16 and above, so Key and Mode stay put.
//
// State is cleared on select and is not stored in the project. press() reads
// this packing only while State is still clear. The player-layer knob hook
// rewrites the high half of a reshaped word and keeps the low 16 bits, but it
// does not write this signature. Turning a knob on the device therefore does
// not save the per-degree table. After a reload with no signature, every
// degree uses the Variation knob. A project that already holds the signature
// plays back the packed table.
void pack_variations(const u8 variations[kDegrees], i32& key_word, i32& mode_word) {
    const u32 bits = pack_bits(variations);
    const u32 low_key = bits & 0xffffu;
    const u32 low_mode = ((bits >> 16) & 0x1fu) | (kPackSignature << 5);
    key_word = static_cast<i32>((static_cast<u32>(key_word) & ~0xffffu) | low_key);
    mode_word = static_cast<i32>((static_cast<u32>(mode_word) & ~0xffffu) | low_mode);
}

bool unpack_variations(i32 key_word, i32 mode_word, u8 variations[kDegrees]) {
    const u32 low_key = static_cast<u32>(key_word) & 0xffffu;
    const u32 low_mode = static_cast<u32>(mode_word) & 0xffffu;
    if ((low_mode >> 5) != kPackSignature) return false;
    const u32 bits = low_key | ((low_mode & 0x1fu) << 16);
    for (u32 i = 0; i < kDegrees; ++i) {
        const u32 value = (bits >> (3u * i)) & 7u;
        if (value >= kVariations) return false;
        variations[i] = static_cast<u8>(value);
    }
    return true;
}

bool release(State&, u32) { return false; }

bool press(State& state, const Controls& controls, u32 note, u32 velocity, Plan& plan) {
    plan.count = 0;
    commit(state, controls);
    const u32 mode = steps(controls.value[1], 3);
    if (mode == kOff) return false;
    const int key = static_cast<int>(steps(controls.value[0], 12));
    const Scale& scale = kScaleTable[scale_step(controls.value[2])];
    const int snapped = snap_up(static_cast<int>(note), key, scale);
    if (snapped < 0) return false;
    const int degree = degree_of(snapped, key, scale);
    if (mode == kChord) {
        i32 pitches[opxy::player::max_tones];
        int variation = state.variation[degree];
        if (variation >= kVariations) variation = kTriad;
        const u32 count = build_chord(snapped, degree, variation, scale, pitches);
        if (!count) return false;
        fill_plan(plan, pitches, count, velocity);
    } else {
        const i32 pitches[1] = {snapped};
        fill_plan(plan, pitches, 1, velocity);
    }
    state.has_last = 1;
    state.last_degree = static_cast<u8>(degree);
    state.last_note = static_cast<u8>(snapped);
    return true;
}

void display(const State& state, const Controls& controls, Display& display) {
    const u32 mode = steps(controls.value[1], 3);
    const int key = static_cast<int>(steps(controls.value[0], 12));
    const u32 scale_index = scale_step(controls.value[2]);
    const Scale& scale = kScaleTable[scale_index];
    const u8 knob = static_cast<u8>(steps(controls.value[3], kVariations));
    display.lit = lit_mask(scale);

    u8 shown = knob;
    int variation = knob;
    if (state.ready && state.has_last && state.last_degree < kDegrees) {
        shown = state.variation[state.last_degree];
        if (shown >= kVariations) shown = knob;
        variation = shown;
        if (knob != static_cast<u8>(state.last_variation)) variation = knob;
    }

    Text line = text(display.text);
    line.add(kKeyName[key]).add(" ").add(kScaleLine[scale_index]);
    if (mode == kOff) {
        line.add("  off");
    } else if (state.has_last && mode == kScale) {
        line.add("  ").add(kKeyName[state.last_note % 12]);
    } else if (state.has_last && mode == kChord && state.last_degree < scale.count) {
        int third = 0, fifth = 0, seventh = 0;
        intervals_of(state.last_note, state.last_degree, variation, scale, third, fifth, seventh);
        char name[24];
        chord_name(name, sizeof name, state.last_note, variation, third, fifth, seventh);
        line.add("  ").add(name);
    }

    Text key_text = text(display.values[0]);
    key_text.add(kKeyName[key]);
    Text mode_text = text(display.values[1]);
    mode_text.add(kModeName[mode < 3 ? mode : 2]);
    Text scale_text = text(display.values[2]);
    scale_text.add(kScaleHeader[scale_index]);
    Text var_text = text(display.values[3]);
    const u8 header_var = state.ready && state.has_last && knob == static_cast<u8>(state.last_variation) ? shown : knob;
    var_text.add(kVariationName[header_var < kVariations ? header_var : 0]);
}
}
