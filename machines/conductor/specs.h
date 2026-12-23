#pragma once
// What the control and the display both know: the musical vocabulary and the
// controls of Conductor's own pages (M2..M4), which the control edits and the
// display names.
#include <opxy/core/Types.hpp>

namespace fmconductor {
using opxy::i32;
using opxy::u32;
using opxy::u16;
using opxy::u8;
typedef __INT8_TYPE__ i8;
typedef __INT16_TYPE__ i16;

const u32 kLanes = 8, kSteps = 16, kTicks = 24, kBarTicks = kSteps * kTicks, kPhrase = 4;

enum Role { kOff, kDrum, kBass, kChord, kPad, kArp, kLead, kPerc, kCounter, kRoles };
static const char* const kRoleNames[kRoles] = {"off", "drums", "bass", "keys", "pad", "texture", "melody", "perc", "counter"};

// Conductor's pages: M1 (the eight saved controls), then its own.
enum Page { kConduct, kLane, kDetail, kRoute, kPages };
static const char* const kPageNames[kPages] = {"lofi", "lanes", "lane", "route"};

static const char* const kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

// The saved controls on M1, by parameter slot: lofi only.
enum Global { kKey, kMood, kEnergy, kSwing, kLength, kMelody, kDrums, kLazy, kGlobals };
static const u8 kGlobalChoices[kGlobals] = {13, 4, 0, 0, 2, 0, 0, 0};
static const char* const kGlobalTitles[kGlobals] = {"key", "mood", "energy", "swing", "length", "melody", "drums", "lazy"};
static const char* const kKeyNames[13] = {"auto", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char* const kMoodNames[4] = {"auto", "warm", "sad", "dreamy"};
static const char* const kLengthNames[2] = {"short", "mid"};

// How a control's value reads.
enum Format { kBlank, kNumber, kSigned, kCentred, kChoice, kNote, kLaneNumber, kTarget, kPadKey };
struct Spec {
    const char* title;
    i16 minimum, maximum, initial;
    u8 format;
    const char* const* choices;
};

static const char* const kLocks[] = {"kick", "acnt", "free"};
static const char* const kRoleChoices[] = {"off", "drums", "bass", "keys", "pad", "tex", "melody", "perc", "count"};
static const char* const kOffOn[] = {"off", "on"};
// Kit 039 diagnostics on M4, saved with the song, the same for every lane:
// how notes start (B, the default, held key; A, kit 036's long gate; C,
// stock's own keyboard key-down and key-up) and a 4 s test note on t4.
static const char* const kStartModes[] = {"B held", "A gate", "C key", "D 036"};

// Kit 046: the drum key map's voices and their default pads, the standard
// OP-XY layout from note 53 (F3): 53 KD1 54 KD2 55 SD1 56 SD2 57 RIM 58 CLP
// 59 TB 60 SH 61 CH 62 CL 63 OH 64 CAB 65 LT1 66 RC 67 MT 68 CC 69 HT 70 COW
// 71 TRI 72 LT2 73 LC 74 WS 75 and 76 (kit specific).
enum KeyVoice { kVKick, kVSnare, kVClap, kVRim, kVHat, kVOpen, kVShaker, kVPerc, kVTomLo, kVTomHi, kKeyVoices };
static const char* const kKeyVoiceNames[kKeyVoices] = {"kick", "snare", "clap", "rim", "ch", "oh", "shaker", "perc", "tom lo", "tom hi"};
static const u8 kDefaultKeys[kKeyVoices] = {53, 55, 58, 57, 61, 63, 60, 59, 65, 67};
static const char* const kPadLabels[24] = {"KD1", "KD2", "SD1", "SD2", "RIM", "CLP", "TB",  "SH",  "CH",  "CL",  "OH",  "CAB",
                                           "LT1", "RC",  "MT",  "CC",  "HT",  "COW", "TRI", "LT2", "LC",  "WS",  "P23", "P24"};
static const char* const kDrumCalls[] = {"key", "036"};

// M2: the selected lane, slot by slot (slot 0 selects the lane).
enum LaneSlot { kRoleSlot = 1, kDens, kOct, kVel };
static const Spec kLaneSpecs[8] = {
    {"lane", 0, 7, 0, kLaneNumber, nullptr},   {"role", 0, 8, 0, kChoice, kRoleChoices},
    {"dens", 0, 100, 50, kCentred, nullptr},   {"oct", -2, 2, 0, kSigned, nullptr},
    {"vel", 0, 100, 80, kNumber, nullptr},     {"", 0, 0, 0, kBlank, nullptr},
    {"", 0, 0, 0, kBlank, nullptr},            {"", 0, 0, 0, kBlank, nullptr}};

// M4: where the selected lane plays (slot 0 selects the lane).
enum RouteSlot { kTargetSlot = 1, kXpose, kMute, kLow, kHigh, kStartSlot, kTestSlot };
static const Spec kRouteSpecs[8] = {
    {"lane", 0, 7, 0, kLaneNumber, nullptr}, {"to", 0, 7, 0, kTarget, nullptr},
    {"xpose", -24, 24, 0, kSigned, nullptr}, {"mute", 0, 1, 0, kChoice, kOffOn},
    {"low", 0, 127, 0, kNote, nullptr},      {"high", 0, 127, 127, kNote, nullptr},
    {"start", 0, 3, 0, kChoice, kStartModes}, {"test4s", 0, 1, 0, kChoice, kOffOn}};

// Kit 046: on M4 a drums or perc lane trades xpose, low and high (which
// drums never use) for the drum call and the key map: pick a voice, turn
// key to its pad.
enum DrumRouteSlot { kCallSlot = kXpose, kVoiceSlot = kLow, kKeySlot = kHigh };
static const Spec kDrumRouteSpecs[3] = {
    {"hit", 0, 1, 0, kChoice, kDrumCalls}, {"voice", 0, kKeyVoices - 1, 0, kChoice, kKeyVoiceNames},
    {"key", 0, 127, 53, kPadKey, nullptr}};
inline bool drum_role(u32 role) { return role == kDrum || role == kPerc; }

// M3: the selected lane's notes; lofi has no per-role controls.
static const Spec kBlankSpec = {"", 0, 0, 0, kBlank, nullptr};


// The control of `page` at `slot` for a lane in `role`.
inline const Spec& spec(u32 page, u32 slot, u32 role) {
    if (slot >= 8) return kBlankSpec;
    if (page == kLane) return kLaneSpecs[slot];
    if (page == kRoute && drum_role(role) && (slot == kCallSlot || slot == kVoiceSlot || slot == kKeySlot))
        return kDrumRouteSpecs[slot == kCallSlot ? 0 : slot == kVoiceSlot ? 1 : 2];
    if (page == kRoute) return kRouteSpecs[slot];
        return kBlankSpec;
}

// A global control's value from its saved Q31 word: an enum's choice, as
// stock's stepped edits store it, or a percentage.
inline i32 global_value(u32 slot, i32 word) {
    const u32 q15 = word < 0 ? 0 : static_cast<u32>(word) >> 16;
    if (slot < kGlobals && kGlobalChoices[slot]) {
        const u32 choice = (q15 * kGlobalChoices[slot]) >> 15;
        return static_cast<i32>(choice < kGlobalChoices[slot] ? choice : kGlobalChoices[slot] - 1u);
    }
    return static_cast<i32>((q15 * 100u + 16384u) >> 15);
}

inline i32 floor_div(i32 a, i32 b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

// "C4", "F#2": MIDI note names.
inline void note_name(char* out, i32 note) {
    u32 n = 0;
    for (const char* c = kNoteNames[((note % 12) + 12) % 12]; *c; ++c) out[n++] = *c;
    i32 octave = floor_div(note, 12) - 1;
    if (octave < 0) { out[n++] = '-'; octave = -octave; }
    if (octave >= 10) out[n++] = static_cast<char>('0' + octave / 10);
    out[n++] = static_cast<char>('0' + octave % 10);
    out[n] = 0;
}

inline void number(char* out, i32 value, bool sign) {
    u32 n = 0;
    if (value < 0) { out[n++] = '-'; value = -value; }
    else if (sign && value > 0) out[n++] = '+';
    char reverse[8];
    u32 r = 0;
    do { reverse[r++] = static_cast<char>('0' + value % 10); value /= 10; } while (value && r < 8);
    while (r) out[n++] = reverse[--r];
    out[n] = 0;
}

// A control's value as its page shows it, at most 7 characters.
inline void format(char* out, const Spec& s, i32 value) {
    switch (s.format) {
    case kNumber: number(out, value, false); break;
    case kSigned: number(out, value, true); break;
    case kCentred: number(out, value - 50, true); break;
    case kChoice: {
        u32 n = 0;
        const i32 i = value < s.minimum ? s.minimum : value > s.maximum ? s.maximum : value;
        for (const char* c = s.choices[i - s.minimum]; *c && n < 7; ++c) out[n++] = *c;
        out[n] = 0;
        break;
    }
    case kNote: note_name(out, value); break;
    case kPadKey: {
        // "SD1 G3": the standard layout's pad label, then the note.
        u32 n = 0;
        if (value >= 53 && value <= 76)
            for (const char* c = kPadLabels[value - 53]; *c; ++c) out[n++] = *c;
        if (n) out[n++] = ' ';
        note_name(out + n, value);
        break;
    }
    case kLaneNumber: number(out, value + 1, false); break;
    case kTarget: out[0] = 't'; number(out + 1, value + 1, false); break;
    default: out[0] = 0;
    }
}
}
