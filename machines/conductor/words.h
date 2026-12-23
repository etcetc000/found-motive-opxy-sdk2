#pragma once
// The words the control passes its display each tick (Overlay::display): the
// display reads the saved controls itself, and everything else from these.
// The last nine words carry what the shown page draws, laid out by page.
#include "generator.h"

namespace fmconductor {
enum Word {
    kState,     // page 2 | lane 3 | shift 1 | playing 1 | step 4 | bar in phrase 2 | frozen 1 | lane frozen 1 | variation 2 | lane variation 2
    kValues0,   // the page's slots 0..3, each value + 128
    kValues1,   // and 4..7
    kSeed,      // seed label 16 | fill 7 | lane fill 7
    kRolesWord, // each lane's role, 4 bits
    kTargets,   // each lane's track, 3 bits
    kActivity,  // lanes that just played 8 | muted lanes 8
    kPayload,
    kWords = kPayload + 9,
};
// M1: the song: its chords, section and place, then the phrase's drums, a
// word a bar, 2 bits a step.
enum ConductWord { kChords = kPayload, kPhraseRhythm, kSongWord = kPayload + 5, kPhraseChords, kSongExtra };
// kChords: chord 8 | next chord 8 | section 4 | key 4 | minor 1
// kSongWord: song number 12 | bar in song 8 | song bars 8
// kPhraseChords: the phrase's four bars' first chords, 8 bits each
// kSongExtra: next section 4 | kick 4 | verse shape 5 | hook shape 5
enum Beat { kBeatRest, kBeatAccent, kBeatBack, kBeatKick };
// M2: each lane's bar, 16 steps a lane, two lanes a word; then its accents.
enum LanesWord { kHits = kPayload, kAccents = kPayload + 4 };
// M3: the selected lane's bar on twelve rows, or eight drum voices.
enum RollWord { kRange = kPayload, kRoll };  // kRange: lowest row's pitch 7 | semitones a row 4 | drum 1
const u32 kRollRows = 12, kDrumRows = 8;
const u32 kAccentVelocity = 100;

struct Words { u32 v[kWords]; };
struct Position { u32 tick; bool playing; };

inline u32 field(u32 word, u32 shift, u32 bits) { return word >> shift & ((1u << bits) - 1u); }
inline bool bit(const u32* w, u32 first, u32 index) { return (w[first + index / 32] >> (index % 32) & 1) != 0; }
inline void set_bit(Words& w, u32 first, u32 index) { w.v[first + index / 32] |= 1u << (index % 32); }

inline void conduct_words(const Song& song, const Globals& globals, u32 take, i32 since, Words& w) {
    Place at;
    locate(take, globals, since, song.frozen_at, at);
    Tune t;
    make_tune(take, at.number, globals, t);
    const u32 step_half = 0;
    const u8 now = chord_of(t, at.section, at.section_bar, step_half);
    const u8 next = chord_of(t, at.section, at.section_bar, 1) != now ? chord_of(t, at.section, at.section_bar, 1)
                                                                       : chord_of(t, at.section, at.section_bar + 1, 0);
    w.v[kChords] = now | static_cast<u32>(next) << 8 | at.section << 16 | static_cast<u32>(t.key) << 20 | static_cast<u32>(t.minor) << 24;
    w.v[kSongWord] = (at.number & 0xfff) | static_cast<u32>(at.bar & 0xff) << 12 | static_cast<u32>(at.length & 0xff) << 20;
    w.v[kSongExtra] = at.next_section | (t.beat.kick >> 1 & 15u) << 4 | (t.verse_shape & 31u) << 8 | (t.hook_shape & 31u) << 13;
    const i32 first = since - (at.section_bar & 3);
    const Groove& g = t.beat;
    for (u32 b = 0; b < kPhrase; ++b) {
        Place p;
        locate(take, globals, first + static_cast<i32>(b), song.frozen_at, p);
        w.v[kPhraseChords] |= static_cast<u32>(chord_of(t, p.section, p.section_bar, 0)) << (8 * b);
        if (drum_level(p.section) == 0 || p.number != at.number) continue;
        for (u32 i = 0; i < kSteps; ++i) {
            const u32 beat = g.kick >> i & 1 ? kBeatKick : g.snare >> i & 1 ? kBeatBack : g.hats >> i & 1 ? kBeatAccent : kBeatRest;
            w.v[kPhraseRhythm + b] |= beat << (2 * i);
        }
    }
}

inline void lanes_words(const Bar& bar, Words& w) {
    for (u32 i = 0; i < bar.count; ++i) {
        const Event& e = bar.events[i];
        const u32 index = e.lane * kSteps + e.tick / kTicks;
        set_bit(w, kHits, index);
        if (e.velocity >= kAccentVelocity) set_bit(w, kAccents, index);
    }
}

// Twelve rows of one semitone, centred on the notes, or of as many as the
// lane's span needs.
inline void roll_words(const Bar& bar, u32 lane, bool drum, Words& w) {
    i32 low = 127, high = 0;
    for (u32 i = 0; i < bar.count; ++i) {
        const Event& e = bar.events[i];
        if (e.lane != lane) continue;
        if (e.pitch < low) low = e.pitch;
        if (e.pitch > high) high = e.pitch;
    }
    if (low > high) low = high = 60;
    const i32 rows = kRollRows, span = high - low + 1;
    const i32 band = drum || span <= rows ? 1 : (span + rows - 1) / rows;
    if (band == 1) low = clampi(low - (rows - span) / 2, 0, 128 - rows);
    w.v[kRange] = static_cast<u32>(low) | static_cast<u32>(band) << 7 | (drum ? 1u : 0u) << 11;
    for (u32 i = 0; i < bar.count; ++i) {
        const Event& e = bar.events[i];
        if (e.lane != lane) continue;
        const u32 row = drum ? e.voice % kDrumRows : static_cast<u32>((e.pitch - low) / band);
        const u32 first = e.tick / kTicks, last = drum ? first : (e.tick + e.length - 1u) / kTicks;
        for (u32 s = first; s <= last && s < kSteps; ++s) set_bit(w, kRoll, row * kSteps + s);
    }
}

inline void words(const Song& song, u32 page, u32 lane_index, const Bar& bar, i32 bar_index, Position at,
                  bool shift, const u32* flash_us, const Globals& globals, u32 take, Words& w) {
    for (u32 i = 0; i < kWords; ++i) w.v[i] = 0;
    const Lane& lane = song.lanes[lane_index];
    const u32 step = at.tick / kTicks % kSteps;
    w.v[kState] = page | lane_index << 2 | (shift ? 1u : 0u) << 5 | (at.playing ? 1u : 0u) << 6 | step << 7 |
                  static_cast<u32>(((bar_index % 4) + 4) % 4) << 11 | (song.frozen_at >= 0 ? 1u : 0u) << 13 |
                  (lane.frozen_at >= 0 ? 1u : 0u) << 14 | (song.variation & 3u) << 15 | (lane.variation & 3u) << 17;
    const u32 role = static_cast<u32>(lane.main[kRoleSlot]);
    for (u32 s = 0; s < 8; ++s) {
        i32 value = 0;
        if (page == kLane) value = s == 0 ? static_cast<i32>(lane_index) : lane.main[s];
        else if (page == kRoute) value = s == 0 ? static_cast<i32>(lane_index) : s >= kStartSlot ? song_option(song, s) : lane.route[s];
        // Kit 046: a drums or perc lane's drum call and key map.
        if (page == kRoute && drum_role(role)) {
            const u32 v = song.keys[kKeyVoices] % kKeyVoices;
            if (s == kCallSlot) value = drum_call_036(song) ? 1 : 0;
            else if (s == kVoiceSlot) value = static_cast<i32>(v);
            else if (s == kKeySlot) value = song.keys[v];
        }
        w.v[kValues0 + s / 4] |= static_cast<u32>(value + 128) << (8 * (s % 4));
    }
    w.v[kSeed] = (take & 0xffff) | static_cast<u32>(song.fill) << 16 | static_cast<u32>(lane.fill) << 23;
    for (u32 l = 0; l < kLanes; ++l) {
        const Lane& other = song.lanes[l];
        w.v[kRolesWord] |= static_cast<u32>(other.main[kRoleSlot] & 15) << (4 * l);
        w.v[kTargets] |= static_cast<u32>(other.route[kTargetSlot] & 7) << (3 * l);
        if (flash_us[l]) w.v[kActivity] |= 1u << l;
        if (other.route[kMute]) w.v[kActivity] |= 1u << (8 + l);
    }
    switch (page) {
    case kConduct: conduct_words(song, globals, take, bar_index, w); break;
    case kLane: lanes_words(bar, w); break;
    case kDetail: roll_words(bar, lane_index, role == kDrum, w); break;
    default: break;
    }
}
}
