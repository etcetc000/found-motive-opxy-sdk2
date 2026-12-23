#pragma once
// Conductor's lofi generator: every lane's notes for one bar, a pure function
// of the song, the eight saved controls, the take (a new one each time play
// starts) and the bar since play started, drawn from an integer
// hash. 16 steps a bar, 24 ticks a step (96 per quarter note). Probabilities
// are Q16 (65536 is certain). Firmware links no 64-bit helpers, so every
// product stays within 32 bits.
#include "specs.h"
#include "gmd_tables.h"

namespace fmconductor {

// What a lane keeps, by its pages' slots.
struct Lane {
    i8 main[8];                 // kLaneSpecs
    i8 route[8];                // kRouteSpecs
    u16 salt;
    i16 frozen_at;              // the phrase it holds, or -1
    u8 variation, fill;
};
// What a project keeps: the seed, the shift actions' state and the lanes.
struct Song {
    u16 seed;
    u8 variation, fill;
    i16 frozen_at;
    u16 reserved;
    Lane lanes[kLanes];
    // Kit 046: the drum key map, saved with the project: keys[v] is the pad
    // note drum voice v (kKeyVoiceNames) plays; keys[kKeyVoices] is the voice
    // M4 shows; keys[11] is spare.
    u8 keys[12];
};
struct Globals { i32 v[kGlobals]; };
// Song::reserved (kit 039): bits 0..1 the note start mode (kStartModes), bit 2
// the 4 s test note on t4.
// Kit 045: start mode 3 ("D 036") sends every lane through kit 036's exact
// call, for an A/B test of the drums against the other lanes' held keys.
const u32 kStartAll036 = 3;
inline u32 start_mode(const Song& song) { return song.reserved & 3u; }
// Kit 046: Song::reserved bit 3 picks the drum call: 0 (default) mirrors a
// hand-pressed pad (stock key-down 8d594278 and key-up 8d5941ac), 1 is kit
// 036's call (gate 0x7fffffff:0, flags 0, source 1).
inline bool drum_call_036(const Song& song) { return (song.reserved & 8u) != 0; }
inline void set_drum_call(Song& song, i32 v) {
    song.reserved = static_cast<u16>(v ? song.reserved | 8u : song.reserved & ~8u);
}
inline void default_keys(Song& song) {
    for (u32 v = 0; v < kKeyVoices; ++v) song.keys[v] = kDefaultKeys[v];
    song.keys[kKeyVoices] = 0;
    song.keys[11] = 0;
}
inline bool test_note(const Song& song) { return (song.reserved & 4u) != 0; }
inline i32 song_option(const Song& song, u32 slot) {
    return slot == kStartSlot ? static_cast<i32>(start_mode(song)) : test_note(song) ? 1 : 0;
}
inline void set_song_option(Song& song, u32 slot, i32 value) {
    u32 r = song.reserved;
    if (slot == kStartSlot) r = (r & ~3u) | static_cast<u32>(value & 3);
    else r = (r & ~4u) | (value ? 4u : 0u);
    song.reserved = static_cast<u16>(r);
}
// Kit 039: songs saved before kit 036 (still "CND2") kept lanes 7 and 8 off,
// the old defaults, so perc on t2 and counter on t8 never played. A lane 7 or
// 8 that is off takes its role.
inline void migrate_roles(Song& song) {
    if (song.lanes[6].main[kRoleSlot] == kOff) song.lanes[6].main[kRoleSlot] = static_cast<i8>(kPerc);
    if (song.lanes[7].main[kRoleSlot] == kOff) song.lanes[7].main[kRoleSlot] = static_cast<i8>(kCounter);
}

inline void set_role(Lane& lane, u32 role) {
    lane.main[kRoleSlot] = static_cast<i8>(role);
}
inline void default_song(Song& song) {
    static const u8 roles[kLanes] = {kDrum, kBass, kChord, kLead, kPad, kArp, kPerc, kCounter};
    // Tracks: drums 1, perc 2, bass 3, keys 4, texture 5, melody 6, pad 7,
    // counter-melody 8.
    static const u8 targets[kLanes] = {0, 2, 3, 5, 6, 4, 1, 7};
    song.seed = 0;
    song.variation = 0;
    song.fill = 50;
    song.frozen_at = -1;
    song.reserved = 0;
    default_keys(song);
    for (u32 l = 0; l < kLanes; ++l) {
        Lane& lane = song.lanes[l];
        for (u32 s = 0; s < 8; ++s) {
            lane.main[s] = static_cast<i8>(kLaneSpecs[s].initial);
            lane.route[s] = static_cast<i8>(kRouteSpecs[s].initial);
        }
        lane.route[kTargetSlot] = static_cast<i8>(targets[l]);
        lane.salt = 0;
        lane.frozen_at = -1;
        lane.variation = 0;
        lane.fill = 100;
        set_role(lane, roles[l]);
    }
}

// One note of a bar: its tick from the bar's start, lane, MIDI pitch,
// velocity, length in ticks and drum voice (0..7), or kMelodic.
const u8 kMelodic = 255;
struct Event { u16 tick, length; u8 lane, pitch, velocity, voice; };
const u32 kEventCapacity = 192;
struct Bar { u32 count; Event events[kEventCapacity]; };

// Integer hash: the only source of randomness.
inline u32 mix(u32 h, u32 v) {
    h = (h ^ v) * 0x9e3779b1u;
    h ^= h >> 15;
    h *= 0x85ebca6bu;
    return h ^ (h >> 13);
}
inline u32 finish(u32 h) {
    h = (h ^ (h >> 16)) * 0x27d4eb2du;
    return h ^ (h >> 15);
}
inline u32 hash(u32 a) { return finish(mix(0x811c9dc5u, a)); }
inline u32 hash(u32 a, u32 b) { return finish(mix(mix(0x811c9dc5u, a), b)); }
inline u32 hash(u32 a, u32 b, u32 c) { return finish(mix(mix(mix(0x811c9dc5u, a), b), c)); }
inline u32 hash(u32 a, u32 b, u32 c, u32 d) { return finish(mix(mix(mix(mix(0x811c9dc5u, a), b), c), d)); }
inline u32 hash(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    return finish(mix(mix(mix(mix(mix(mix(0x811c9dc5u, a), b), c), d), e), f));
}
inline u32 seed_label(u32 seed) { return hash(0xc0de, seed) & 0xffff; }

// Q16 probabilities.
const i32 kCertain = 65536;
inline bool chance(u32 h, i32 q16) { return q16 > 0 && (q16 >= kCertain || static_cast<i32>(h >> 16) < q16); }
// numerator / denominator in Q16, for 0 <= numerator and 0 < denominator.
inline i32 q16(i32 numerator, i32 denominator) {
    u32 n = static_cast<u32>(numerator < 0 ? 0 : numerator), d = static_cast<u32>(denominator);
    if (n >= d) return kCertain;
    while (n > 0xffffu) { n >>= 1; d >>= 1; }
    return static_cast<i32>((n << 16) / d);
}
// h scaled to 0..n-1, for n <= 65536.
inline u32 pick(u32 h, u32 n) { return ((h >> 16) * n) >> 16; }
inline i32 clampi(i32 v, i32 lo, i32 hi) { return v < lo ? lo : v > hi ? hi : v; }
// round(n / d) for d > 0, halves up; 2n + d within 32 bits.
inline i32 round_div(i32 n, i32 d) { return floor_div(2 * n + d, 2 * d); }

inline i32 phrase_of(i32 bar) { return floor_div(bar, kPhrase); }
inline i32 frozen_phrase(i32 p, i32 a, i32 b = -1) {
    if (a >= 0 && a < p) p = a;
    if (b >= 0 && b < p) p = b;
    return p;
}

// The phrase a slot last mutated in: evolution without stored state. Each
// phrase, a slot redraws with probability `prob`.
inline i32 epoch(u32 seed, u32 slot, i32 p, i32 prob) {
    if (prob <= 0) return 0;
    for (i32 q = p; q > 0 && q > p - 48; --q)
        if (chance(hash(seed, 0x77, slot, static_cast<u32>(q)), prob)) return q;
    return 0;
}

// ---------------------------------------------------------------- lofi
// Kit 033: every song is invented from its seed by rules, not picked from
// fixed tables. Ideas, not code or data, from: common-practice functional
// harmony (tonic, predominant, dominant; ii-V; secondary dominants; borrowed
// iv, bVI, bVII; chromatic passing chords), motivic development (statement,
// answer, sequence, displacement, fragment), Magenta's GrooVAE/Drumify
// (humanised timing and velocity on a fixed backbone) and Vibert Thio's Lofi
// Player (sections that bring layers in and out). Small tables below are only
// weights and flavours for the rules.

// Chord qualities: third, fifth, seventh (or sixth), extension (0: none).
enum Quality { kMaj7, kM7, kDom7, kM9, kMaj9, kHalfDim, kDom9, kDom7b9, kSus7, kDim7, kSixNine, kM6, kM11, kDom13, kQualities };
static const i8 kQualityTones[kQualities][4] = {
    {4, 7, 11, 0}, {3, 7, 10, 0}, {4, 7, 10, 0},  {3, 7, 10, 14}, {4, 7, 11, 14}, {3, 6, 10, 0}, {4, 7, 10, 14},
    {4, 7, 10, 13}, {5, 7, 10, 14}, {3, 6, 9, 0}, {4, 7, 9, 14},  {3, 7, 9, 14},  {3, 7, 10, 17}, {4, 7, 10, 21}};
static const char* const kQualityNames[kQualities] = {"maj7", "m7", "7", "m9", "maj9", "m7b5", "9", "7b9", "7sus", "dim7", "69", "m6", "m11", "13"};

// A chord: root semitones above the key (4 bits) and quality (4 bits).
inline u8 make_chord(i32 root, u32 q) { return static_cast<u8>(((root % 12) + 12) % 12 | q << 4); }
inline i32 chord_root(u8 c) { return c & 15; }
inline i32 chord_quality(u8 c) { return (c >> 4) % kQualities; }
inline bool dominant_family(u32 q) { return q == kDom7 || q == kDom9 || q == kDom7b9 || q == kSus7 || q == kDom13; }
inline bool minor_family(u32 q) { return q == kM7 || q == kM9 || q == kM6 || q == kM11 || q == kHalfDim; }

// Harmonic functions and, per mode, the degrees that can fill them, with weights.
enum Function { kTonic, kPre, kDominant };
struct Degree { u8 root, quality, function, weight; };
static const Degree kDegrees[2][13] = {
    {{0, kMaj7, kTonic, 6}, {9, kM7, kTonic, 3}, {4, kM7, kTonic, 2}, {2, kM7, kPre, 5}, {5, kMaj7, kPre, 5},
     {5, kM7, kPre, 2}, {8, kMaj7, kPre, 1}, {10, kDom9, kPre, 1}, {7, kDom7, kDominant, 6}, {7, kSus7, kDominant, 2},
     {1, kDom7, kDominant, 1}, {11, kHalfDim, kDominant, 1}, {4, kDom7, kDominant, 1}},
    {{0, kM7, kTonic, 6}, {3, kMaj7, kTonic, 2}, {8, kMaj7, kTonic, 2}, {5, kM7, kPre, 5}, {2, kHalfDim, kPre, 2},
     {8, kMaj7, kPre, 2}, {10, kDom7, kPre, 2}, {5, kDom9, kPre, 1}, {7, kDom7b9, kDominant, 5}, {7, kM7, kDominant, 2},
     {10, kDom9, kDominant, 1}, {1, kDom7, kDominant, 1}, {7, kSus7, kDominant, 1}}};

// Function to function, Q16 thresholds of T, then T+S (the rest is D).
static const u16 kFlow[3][2] = {{16000, 49000}, {16000, 36000}, {52000, 63000}};

inline u32 draw_function(u32 h, u32 from) {
    const u32 x = h >> 16;
    return x < kFlow[from][0] ? kTonic : x < kFlow[from][1] ? kPre : kDominant;
}
inline u8 draw_degree(u32 h, u32 minor, u32 function, i32 avoid_root, bool home) {
    u32 total = 0;
    for (u32 i = 0; i < 13; ++i) {
        const Degree& d = kDegrees[minor][i];
        if (d.function == function && d.root != avoid_root) total += d.weight * (home && d.root == 0 ? 3u : 1u);
    }
    u32 x = pick(h, total ? total : 1);
    for (u32 i = 0; i < 13; ++i) {
        const Degree& d = kDegrees[minor][i];
        if (d.function != function || d.root == avoid_root) continue;
        const u32 w = d.weight * (home && d.root == 0 ? 3u : 1u);
        if (x < w) return make_chord(d.root, d.quality);
        x -= w;
    }
    return make_chord(function == kDominant ? 7 : function == kPre ? 5 : 0, minor ? kM7 : kMaj7);
}

// Extensions: richness 0 plain sevenths .. 2 lush 9ths, 11ths and 13ths.
inline u8 extend(u8 c, u32 h, u32 rich, bool to_minor) {
    u32 q = chord_quality(c);
    const bool up = chance(h, rich == 0 ? 14000 : rich == 1 ? 34000 : 50000);
    const bool far = rich >= 1 && chance(hash(h, 1), rich == 2 ? 30000 : 14000);
    switch (q) {
    case kMaj7: if (up) q = far ? kSixNine : kMaj9; break;
    case kM7: if (up) q = far ? kM11 : kM9; break;
    case kDom7: if (to_minor) q = kDom7b9; else if (up) q = far ? kDom13 : kDom9; break;
    case kDom9: if (to_minor) q = kDom7b9; break;
    default: break;
    }
    return make_chord(chord_root(c), q);
}

// An 8 bar progression, two chords a bar at most, as 16 half bars: built
// from functions by position (home at bar 1, a half cadence near bar 4, a
// predominant at bar 7, a dominant to close bar 8), then decorated with
// secondary dominants, tritone subs, passing diminished chords and ii-Vs.
inline void progression(u32 h, u32 minor, u32 rich, u32 split_rate, bool hook, u8* out) {
    u8 bars[8];
    u32 fn[8];
    for (u32 b = 0; b < 8; ++b) {
        const u32 hb = hash(h, 0x100, b);
        u32 f;
        if (b == 0) f = hook && chance(hb, 26000) ? kPre : chance(hb, 6000) ? kPre : kTonic;
        else if (b == 7) f = kDominant;
        else if (b == 6) f = chance(hb, 52000) ? kPre : kDominant;
        else if (b == 3) f = chance(hb, 36000) ? kDominant : kPre;
        else if (b == 4) f = fn[3] == kDominant ? (chance(hb, 50000) ? kTonic : kPre) : draw_function(hb, fn[3]);
        else f = draw_function(hb, fn[b - 1]);
        if (b == 6 && f == kDominant && fn[5] == kDominant) f = kPre;
        fn[b] = f;
        bars[b] = draw_degree(hash(hb, 1), minor, f, b ? chord_root(bars[b - 1]) : -1, b == 0 || b == 4);
    }
    for (u32 b = 0; b < 8; ++b) {
        const u32 hb = hash(h, 0x200, b);
        u8 first = bars[b], second = bars[b];
        const u8 next = b < 7 ? bars[b + 1] : make_chord(0, minor ? kM7 : kMaj7);
        const i32 r = chord_root(first), nr = chord_root(next);
        const bool next_minor = minor_family(static_cast<u32>(chord_quality(next)));
        // A whole bar turned into the next chord's own dominant.
        if (b > 0 && b < 6 && b != 3 && fn[b] != kDominant && nr != 0 && nr != 7 && chance(hash(hb, 1), 9000))
            first = second = make_chord(nr + 7, next_minor ? kDom7b9 : kDom7);
        else if (b == 7 || chance(hash(hb, 2), static_cast<i32>(split_rate))) {
            const u32 kind = pick(hash(hb, 3), 5);
            if (b == 7 && fn[6] != kDominant && kind < 2) {
                first = draw_degree(hash(hb, 4), minor, kPre, -1, false);  // ii-V in one bar
            } else if (kind == 0 || kind == 1) {
                second = make_chord(nr + 7, next_minor ? kDom7b9 : kDom7);  // secondary dominant
            } else if (kind == 2) {
                second = make_chord(nr + 1, kDom7);  // tritone sub
            } else if (kind == 3 && ((nr - r + 12) % 12 == 2)) {
                second = make_chord(r + 1, kDim7);  // chromatic passing diminished
            } else if (kind == 3 && b != 7) {
                second = make_chord(r, (minor_family(static_cast<u32>(chord_quality(first))) ? kM6 : kSixNine));
            } else if (fn[b] == kPre && b < 7) {
                second = make_chord(nr == 0 ? 7 : nr + 7, kDom7);  // ii-V into the next
            }
        }
        if (b == 7 && !dominant_family(static_cast<u32>(chord_quality(second))) && chord_quality(second) != kHalfDim && chord_quality(second) != kDim7)
            second = make_chord(7, minor ? kDom7b9 : kDom7);
        const bool resolve_minor = b == 7 ? minor != 0 : next_minor;
        out[2 * b + 1] = extend(second, hash(hb, 6), rich, resolve_minor);
        out[2 * b] = first == second ? out[2 * b + 1] : extend(first, hash(hb, 5), rich, false);
    }
}
// The progression's shape: its 16 roots, hashed.
inline u32 shape_of(const u8* p) {
    u32 h = 0x5a;
    for (u32 i = 0; i < 16; ++i) h = mix(h, static_cast<u32>(chord_root(p[i])));
    return finish(h) & 0xffff;
}

// Grooves, drawn per song from drumming statistics (gmd_tables.h): the kick
// is one of the commonest real kick bars or built step by step from the
// measured odds, the snare anchors 2 and 4 (or 3 in a half-time song, at the
// measured rate), hats, ghosts and the open hat follow the measured odds, and
// an alternate kick moves one hit for variation inside a section.
struct Groove { u16 kick, snare, hats, ghosts, kick_alt, open, half, classic; };
// Now and then (about 1 song in 6) a classic boom bap style grid, written for
// this kit as simple steps by feel, not a reproduction of any record: kick,
// snare, hats, ghosts, open hat, half time. Bit n is step n (0 = beat 1).
struct Classic { u16 kick, snare, hats, ghosts, open, half; };
static const Classic kClassics[8] = {
    {0x0481, 0x1010, 0x5555, 0x0000, 0x4000, 0},  // "impeach" feel: 1, the a of 2, the + of 3
    {0x2441, 0x1010, 0xbfff, 0x8280, 0x4000, 0},  // "funky drummer" feel: busy 16th hats, ghosts round the snare
    {0x0c05, 0x1010, 0x5555, 0x8280, 0x0000, 0},  // "amen" feel: 1, 1+, 3+, 3a, ghosted 2a, 3e, 4a
    {0x0c83, 0x1010, 0x5555, 0x0000, 0x0000, 0},  // "levee" feel: heavy double kick on 1, then 2a, 3+, 3a
    {0x0485, 0x1010, 0x5555, 0x4000, 0x0000, 0},  // "synthetic substitution" feel: 1, 1+, 2a, 3+
    {0x0449, 0x1010, 0x5555, 0x0200, 0x0000, 0},  // "apache" feel: 1, 1a, 2+, 3+ with a ghost on 3e
    {0x0409, 0x1010, 0x5555, 0x2080, 0x0000, 0},  // lazy "dilla" style swing feel: 1, 1a, 3+, swung and late
    {0x4841, 0x0100, 0xffff, 0x0000, 0x0000, 1},  // half time "trap lite" feel: snare on 3, 16th hats
};
const u32 kClassicOdds = 65536 / 6;
const u32 kLazyClassic = 7;
inline bool odds(u32 h, u8 p255) { return chance(h, static_cast<u32>(p255) * 257); }
inline void groove_alternate(u32 h, Groove& g);
inline void make_groove(u32 h, i32 energy, Groove& g) {
    g.classic = 0;
    if (chance(hash(h, 0x30b), kClassicOdds)) {
        const u32 i = pick(hash(h, 0x30c), 8);
        const Classic& k = kClassics[i];
        g.kick = k.kick; g.snare = k.snare; g.hats = static_cast<u16>(k.hats & ~k.open); g.ghosts = k.ghosts; g.open = k.open; g.half = k.half;
        g.classic = static_cast<u16>(i + 1);
        groove_alternate(h, g);
        return;
    }
    g.half = chance(hash(h, 0x30a), gmd::kHalfTime) ? 1 : 0;
    g.snare = g.half ? 0x0100 : 0x1010;
    if (chance(hash(h, 0x300), gmd::kKickBarShare)) {
        u32 total = 0;
        for (u32 i = 0; i < 12; ++i) total += gmd::kKickBars[i] ? gmd::kKickBarCounts[i] : 0;
        u32 r = pick(hash(h, 0x301), total), i = 0;
        while (r >= gmd::kKickBarCounts[i]) r -= gmd::kKickBarCounts[i++];
        g.kick = gmd::kKickBars[i];
    } else {
        for (u32 tries = 0;; ++tries) {
            g.kick = 0;
            u32 count = 0;
            for (u32 s = 0; s < 16; ++s)
                if (count < 6 && odds(hash(h, 0x302, s, tries), gmd::kKick[s])) { g.kick = static_cast<u16>(g.kick | 1u << s); ++count; }
            if (count >= 2 || tries >= 7) break;
        }
        if (!g.kick) g.kick = 0x0101;
    }
    if (g.half) g.kick = static_cast<u16>(g.kick & ~0x0100u);
    // One extra snare at most, where drummers put them.
    for (u32 s = 0; s < 16; ++s)
        if (!(g.snare >> s & 1) && s != 4 && s != 12 && odds(hash(h, 0x303, s), static_cast<u8>(gmd::kSnare[s] / 2))) {
            g.snare = static_cast<u16>(g.snare | 1u << s);
            break;
        }
    g.hats = 0x1111;
    for (u32 s = 0; s < 16; ++s)
        if (odds(hash(h, 0x304, s), static_cast<u8>(clampi(gmd::kHat[s] * (70 + energy * 6 / 10) / 100, 0, 255))))
            g.hats = static_cast<u16>(g.hats | 1u << s);
    g.open = 0;
    for (u32 s = 2; s < 16; s += 2)
        if (!g.open && odds(hash(h, 0x306, s), gmd::kOpen[s])) g.open = static_cast<u16>(1u << s);
    g.hats = static_cast<u16>(g.hats & ~g.open);
    g.ghosts = 0;
    u32 ghosts = 0;
    for (u32 s = 0; s < 16 && ghosts < 4; ++s) {
        if ((g.kick | g.snare) >> s & 1) continue;
        if (odds(hash(h, 0x308, s), static_cast<u8>(clampi(gmd::kGhost[s] * (100 + energy) / 100, 0, 255)))) { g.ghosts = static_cast<u16>(g.ghosts | 1u << s); ++ghosts; }
    }
    groove_alternate(h, g);
}
// The alternate kick: one hit toggled, at a step weighted by the kick odds.
inline void groove_alternate(u32 h, Groove& g) {
    u32 total = 0;
    for (u32 s = 1; s < 16; ++s) total += gmd::kKick[s];
    u32 r = pick(hash(h, 0x309), total), m = 1;
    while (r >= gmd::kKick[m]) r -= gmd::kKick[m++];
    g.kick_alt = static_cast<u16>(g.kick ^ 1u << m);
    if (g.half) g.kick_alt = static_cast<u16>(g.kick_alt & ~0x0100u);
    if (!g.kick_alt) g.kick_alt = g.kick;
}

// Sections and plans.
enum Section { kIntro, kSoft, kMain, kHook, kBreak, kOutro, kSections };
static const char* const kSectionNames[kSections] = {"intro", "light", "main", "hook", "break", "outro"};
struct Part { u8 section, bars; };
const u32 kPlanParts = 9;

// A song's plan, invented per song: a 2 or 4 bar drumless intro, groove
// sections in 4 bar units (an optional light start, a main, a hook, a 2 or 4
// bar break with no drums, maybe more main, the hook again) and a 2 bar outro.
// Short songs run 20..26 bars (60..78 s at 80 BPM), mid 26..32 (78..96 s).
inline u32 make_plan(u32 h, u32 length_class, Part* parts) {
    for (u32 i = 0; i < kPlanParts; ++i) { parts[i].section = kOutro; parts[i].bars = 0; }
    const u32 intro = hash(h, 0x400) >> 31 ? 4 : 2;
    u32 brk = hash(h, 0x401) >> 31 ? 4 : 2;
    u32 units;
    if (length_class == 0) units = intro + brk >= 6 && chance(hash(h, 0x402), 30000) ? 3 : 4;
    else units = intro + brk <= 6 && chance(hash(h, 0x402), 36000) ? 6 : 5;
    if (length_class == 0 && units == 4 && intro + brk == 8) brk = 2;
    if (length_class == 0 && units == 3 && intro + brk < 8) brk = 4;
    // Units: soft, main, hook A, main 2, hook B, each 0..2 (hooks and main at least 1).
    u32 u[5] = {0, 1, 1, 0, 1};
    u32 left = units - 3;
    for (u32 k = 0; left && k < 12; ++k) {
        const u32 w = pick(hash(h, 0x403, k), 5);
        const u32 cap = w == 0 ? 1 : w == 3 ? 1 : 2;
        if (u[w] < cap) { ++u[w]; --left; }
    }
    const bool main2_first = u[3] && chance(hash(h, 0x404), 22000);
    u32 n = 0;
    parts[n].section = kIntro; parts[n++].bars = static_cast<u8>(intro);
    if (u[0]) { parts[n].section = kSoft; parts[n++].bars = 4; }
    parts[n].section = kMain; parts[n++].bars = static_cast<u8>(4 * u[1]);
    parts[n].section = kHook; parts[n++].bars = static_cast<u8>(4 * u[2]);
    if (main2_first) { parts[n].section = kMain; parts[n++].bars = static_cast<u8>(4 * u[3]); }
    parts[n].section = kBreak; parts[n++].bars = static_cast<u8>(brk);
    if (u[3] && !main2_first) { parts[n].section = kMain; parts[n++].bars = static_cast<u8>(4 * u[3]); }
    parts[n].section = kHook; parts[n++].bars = static_cast<u8>(4 * u[4]);
    parts[n].section = kOutro; parts[n++].bars = 2;
    u32 total = 0;
    for (u32 i = 0; i < n; ++i) total += parts[i].bars;
    return total;
}

// Choices that never repeat song to song without any stored state: even songs
// draw freely; odd songs draw again until they differ from both neighbours.
inline u32 song_hash(u32 take, u32 number, u32 salt) { return hash(take, number, salt, 0x5096); }

// The key: free on even songs; odd songs move from the song before by a
// fourth, fifth, step or third, never onto the next song's key.
inline i32 raw_key(u32 take, u32 number) { return static_cast<i32>(pick(song_hash(take, number, 0x6b), 12)); }
inline i32 song_key(u32 take, u32 number, const Globals& g) {
    if (g.v[kKey]) return g.v[kKey] - 1;
    if (!(number & 1)) return raw_key(take, number);
    static const u8 kMoves[8] = {5, 7, 2, 10, 3, 9, 4, 8};
    const i32 before = raw_key(take, number - 1), after = raw_key(take, number + 1);
    const u32 o = pick(song_hash(take, number, 0x6c), 8);
    for (u32 i = 0; i < 8; ++i) {
        const i32 k = (before + kMoves[(o + i) % 8]) % 12;
        if (k != after) return k;
    }
    return (before + 1) % 12;
}
inline u32 song_minor(u32 take, u32 number, const Globals& g) {
    const i32 mood = g.v[kMood];
    if (mood == 1) return 0;
    if (mood == 2) return 1;
    return chance(song_hash(take, number, 0x6d), mood == 3 ? 32768 : 36000) ? 1 : 0;
}
inline u32 song_rich(u32 take, u32 number, const Globals& g) {
    return g.v[kMood] == 3 ? 1 + pick(song_hash(take, number, 0x6e), 2) : pick(song_hash(take, number, 0x6e), 3);
}
inline u32 song_split(u32 take, u32 number) { return 6000 + pick(song_hash(take, number, 0x6f), 4) * 7000; }
inline void song_verse(u32 take, u32 number, const Globals& g, u32 tries, u8* out) {
    progression(song_hash(take, number, 0x70 + tries * 0x10000), song_minor(take, number, g), song_rich(take, number, g),
                song_split(take, number), false, out);
}
inline void song_groove(u32 take, u32 number, const Globals& g, u32 tries, Groove& out) {
    make_groove(song_hash(take, number, 0x71 + tries * 0x10000), g.v[kEnergy], out);
}

// One song, as the generator needs it.
// Swing as an MPC style percentage in tenths: 500 straight, 667 triplets.
// The Swing control sets the centre, 50% at 0 up to 75% at 100; each song
// moves it up to 3 points either way so songs differ (54..60% at the default
// 28, centred on 57%), and the lazy classic grid swings 5 points harder.
// At 0 the swing stays straight, so the control always wins.
const i32 kSwingVary = 30, kSwingDilla = 50;
inline i32 swing_pct_x10(i32 control, u32 h, bool dilla) {
    if (control <= 0) return 500;
    const i32 vary = static_cast<i32>(pick(h, 7)) * 10 - kSwingVary;
    return clampi(500 + control * 250 / 100 + vary + (dilla ? kSwingDilla : 0), 500, 750);
}
// The delay of every second 16th, in ticks (24 a 16th): (S - 50%) of an 8th.
inline i32 swing_ticks(i32 pct_x10) { return ((pct_x10 - 500) * 48 + 500) / 1000; }

struct Tune {
    u32 seed;
    i32 key;               // 0..11, the tonic
    u8 minor, mode, rich, melody_low;
    u8 dark;               // 0 as written, 1 a shade darker, 2 dark (kit 037)
    u8 verse[16], hook[16];
    u16 verse_shape, hook_shape;
    Groove beat;
    u8 alt_mode, hat_accent, fill_rate, entry;
    i32 swing;             // ticks on odd steps
    i16 swing_pct_x10;     // the song's swing, MPC style
    u8 parts_count, length;
    Part parts[kPlanParts];
};

// Darker colour on some songs (kit 037): fewer high extensions, the major
// key's IV borrowed as minor iv, some predominants swapped for bVI or bVII,
// and in minor some dominants softened to a modal minor v. Home bars (1 and
// 5) and the closing dominant are never touched, so the song still resolves.
inline u8 darker(u8 c, u32 h, u32 dark, u32 minor, u32 slot, bool after_dominant) {
    u32 q = chord_quality(c);
    const i32 r = chord_root(c);
    // High extensions come down to the plain seventh or ninth.
    if (q == kSixNine || q == kMaj9) q = dark == 2 || chance(h, 32000) ? kMaj7 : q;
    else if (q == kDom13) q = kDom9;
    else if (q == kM11) q = kM9;
    const bool home = slot < 2 || slot == 8 || slot == 9, close = slot >= 14;
    if (!home && !close) {
        const u32 x = hash(h, 1) >> 16;
        if (!minor && r == 5 && (q == kMaj7 || q == kMaj9) && x < (dark == 2 ? 40000u : 24000u)) q = kM7;  // minor iv
        else if (!minor && !after_dominant && (r == 2 || r == 5) && minor_family(q) && x < (dark == 2 ? 14000u : 7000u))
            return make_chord(x & 1 ? 8 : 10, x & 1 ? kMaj7 : kDom9);  // borrowed bVI or bVII
        else if (minor && r == 7 && q == kDom7b9 && x < (dark == 2 ? 16000u : 8000u)) q = kM7;  // modal v
        else if (minor && r == 0 && q == kM7 && x < 20000u) q = kM9;  // a darker minor 9 colour
    }
    return make_chord(r, q);
}
inline void darken(u8* p, u32 h, u32 dark, u32 minor) {
    if (!dark) return;
    for (u32 i = 0; i < 16; ++i)
        p[i] = darker(p[i], hash(h, i / 2, p[i]), dark, minor, i, i > 0 && dominant_family(static_cast<u32>(chord_quality(p[i - 1]))));
}

inline u32 song_length(u32 take, u32 number, const Globals& g) {
    Part parts[kPlanParts];
    return make_plan(song_hash(take, number, 0x72), static_cast<u32>(g.v[kLength]), parts);
}

inline void make_tune(u32 take, u32 number, const Globals& g, Tune& t) {
    t.seed = song_hash(take, number, 0x70e);
    const u32 h = t.seed;
    t.key = song_key(take, number, g);
    t.minor = static_cast<u8>(song_minor(take, number, g));
    t.mode = static_cast<u8>(t.minor ? (chance(hash(h, 1), 26000) ? 2 : 1) : 0);  // ionian, aeolian, dorian
    t.rich = static_cast<u8>(song_rich(take, number, g));
    // The verse progression, drawn again on odd songs until its shape differs
    // from both neighbours'.
    u8 other[16];
    u32 before = 0, after = 0;
    if (number & 1) {
        song_verse(take, number - 1, g, 0, other);
        before = shape_of(other);
        song_verse(take, number + 1, g, 0, other);
        after = shape_of(other);
    }
    for (u32 tries = 0; tries < 8; ++tries) {
        song_verse(take, number, g, tries, t.verse);
        t.verse_shape = static_cast<u16>(shape_of(t.verse));
        if (!(number & 1) || (t.verse_shape != before && t.verse_shape != after)) break;
    }
    // The hook: its own progression, or the verse's first half with a new answer.
    progression(hash(h, 0x73), t.minor, t.rich, song_split(take, number) + 6000, true, t.hook);
    if (chance(hash(h, 0x74), 26000))
        for (u32 i = 0; i < 8; ++i) t.hook[i] = t.verse[i];
    t.hook_shape = static_cast<u16>(shape_of(t.hook));
    // The groove, the same way.
    Groove other_beat;
    u32 kb = 0x10000, ka = 0x10000;
    if (number & 1) {
        song_groove(take, number - 1, g, 0, other_beat);
        kb = other_beat.kick;
        song_groove(take, number + 1, g, 0, other_beat);
        ka = other_beat.kick;
    }
    for (u32 tries = 0; tries < 8; ++tries) {
        song_groove(take, number, g, tries, t.beat);
        if (!(number & 1) || (t.beat.kick != kb && t.beat.kick != ka)) break;
    }
    t.alt_mode = static_cast<u8>(pick(hash(h, 0x75), 3));     // none, every other bar, every fourth
    t.hat_accent = static_cast<u8>(pick(hash(h, 0x76), 3));   // on beats, on offbeats, flat
    t.fill_rate = static_cast<u8>(pick(hash(h, 0x77), 3));
    t.entry = static_cast<u8>(pick(hash(h, 0x78), 4));        // who waits in the first main
    t.melody_low = static_cast<u8>(pick(hash(h, 12), 2));
    // About a third of songs stay as written, the rest a shade or more darker.
    { const u32 d = hash(h, 0x79) >> 16; t.dark = static_cast<u8>(d < 22000 ? 0 : d < 48000 ? 1 : 2); }
    darken(t.verse, hash(h, 0x7a), t.dark, t.minor);
    darken(t.hook, hash(h, 0x7b), t.dark, t.minor);
    t.swing_pct_x10 = static_cast<i16>(swing_pct_x10(g.v[kSwing], hash(h, 13), t.beat.classic == kLazyClassic));
    t.swing = swing_ticks(t.swing_pct_x10);
    t.length = static_cast<u8>(make_plan(song_hash(take, number, 0x72), static_cast<u32>(g.v[kLength]), t.parts));
    t.parts_count = 0;
    while (t.parts_count < kPlanParts && t.parts[t.parts_count].bars) ++t.parts_count;
}

// Where a bar since play started falls: which song, section and bar.
struct Place {
    u32 number;       // the song's place in the stream
    i32 bar;          // bar in the song
    i32 length;       // the song's bars
    u32 section;
    i32 section_bar, section_bars, part;
    u32 next_section; // the section after this one (kIntro: a new song)
    u32 occurrence;   // how many times this section came before in the song
};

inline void locate(u32 take, const Globals& g, i32 since, i16 frozen, Place& out) {
    if (since < 0) since = 0;
    u32 number = 0;
    i32 start = 0;
    for (;;) {
        const i32 length = static_cast<i32>(song_length(take, number, g));
        if (frozen >= 0 && static_cast<u32>(frozen) == number) since = start + (since - start) % length;
        if (since < start + length || number > 4000) {
            out.number = number;
            out.bar = since - start;
            out.length = length;
            break;
        }
        start += length;
        ++number;
    }
    Part parts[kPlanParts];
    make_plan(song_hash(take, number, 0x72), static_cast<u32>(g.v[kLength]), parts);
    i32 b = out.bar;
    u32 seen[kSections] = {};
    for (u32 i = 0; i < kPlanParts; ++i) {
        const i32 n = parts[i].bars;
        if (b < n || i + 1 == kPlanParts || parts[i + 1].bars == 0) {
            out.section = parts[i].section;
            out.section_bar = b;
            out.section_bars = n;
            out.part = static_cast<i32>(i);
            out.occurrence = seen[parts[i].section];
            out.next_section = i + 1 < kPlanParts && parts[i + 1].bars ? parts[i + 1].section : kIntro;
            return;
        }
        ++seen[parts[i].section];
        b -= n;
    }
}

// The chord at half-bar `half` (0 or 1) of a section bar.
inline u8 chord_of(const Tune& t, u32 section, i32 section_bar, u32 half) {
    const i32 b = ((section_bar % 8) + 8) % 8;
    return (section == kHook ? t.hook : t.verse)[2 * b + half];
}
inline u8 tonic_chord(const Tune& t) { return make_chord(0, t.minor ? (t.rich || t.dark ? kM9 : kM7) : (t.rich && !t.dark ? kMaj9 : kMaj7)); }

inline void chord_text(char* out, const Tune& t, u8 c) {
    u32 n = 0;
    for (const char* s = kNoteNames[(t.key + chord_root(c)) % 12]; *s; ++s) out[n++] = *s;
    for (const char* s = kQualityNames[chord_quality(c)]; *s && n < 7; ++s) out[n++] = *s;
    out[n] = 0;
}

// Is pitch class `pc` (0..11, absolute) a chord tone (root, 3rd, 5th, 7th, or
// its extension when `ext`) of chord `c` in key `key`?
inline bool chord_tone(i32 key, u8 c, i32 pitch, bool ext) {
    const i32 root = key + chord_root(c), pc = ((pitch - root) % 12 + 12) % 12;
    const i8* t = kQualityTones[chord_quality(c)];
    if (pc == 0 || pc == t[0] % 12 || pc == t[1] % 12 || pc == t[2] % 12) return true;
    return ext && t[3] && pc == t[3] % 12;
}

// One bar's shared view.
struct Context {
    const Song* song;
    const Globals* g;
    Tune tune;
    Place at;
    u32 bh;            // this bar's hash
    Bar* out;
    u32 lane_index;
    const Lane* lane;
    u16 melody_steps;  // the steps the melody speaks on this bar, drawn first
    i32 bpm_x10;       // the tempo the bar is drawn for, so feel offsets are in ms
};

// Entries and exits, per four bars of a section, from the song's seed. Keys
// and pad never both leave; the hook's melody never leaves.
enum Part4 { kOutMelody = 1, kOutBass = 2, kOutPad = 4, kOutKeys = 8, kOutTexture = 16 };
inline u32 sitting_out(const Context& c) {
    const u32 h = hash(c.tune.seed, 0x5100, static_cast<u32>(c.at.part), static_cast<u32>(c.at.section_bar / 4));
    const u32 sec = c.at.section;
    const bool first_main = sec == kMain && c.at.occurrence == 0 && c.at.section_bar < 4;
    u32 out = 0;
    // The song's entry: in the first four bars of its first main, the melody,
    // the bass, both, or nobody waits.
    if (first_main && c.at.section_bars > 4 && (c.tune.entry & 1)) out |= kOutMelody;
    if (first_main && (c.tune.entry & 2)) out |= kOutBass;
    if (sec == kSoft && chance(hash(h, 2), 32000)) out |= kOutBass;
    if (sec == kHook && chance(hash(h, 3), 30000)) out |= kOutPad;
    else if (sec == kHook && c.at.occurrence > 0 && chance(hash(h, 4), 20000)) out |= kOutKeys;
    if (chance(hash(h, 5), 30000)) out |= kOutTexture;
    return out;
}

inline i32 fold(i32 n, i32 lo, i32 hi) {
    if (lo > hi) return -1;
    while (n < lo) n += 12;
    while (n > hi) n -= 12;
    return n < lo || n < 0 || n > 127 ? -1 : n;
}

// Kit 038: a player's dynamics on the melodic lanes, on top of each part's
// own velocity. Beats lean (one strongest, three next, the 16ths between soft
// as passing and ghost notes), four bar phrases swell to their third bar and
// settle, a section's last bar fades before a break or the outro, the intro,
// break and outro sit back and the hook leans in, higher notes of a chord sit
// a little under its bass, and a small random touch keeps repeats apart. The
// lane's Vel control still scales the result in emit.
inline i32 human(const Context& c, i32 tick, i32 pitch, i32 velocity) {
    const i32 t = tick + 8;  // feel may set a note a little early
    const i32 in_beat = t % (4 * static_cast<i32>(kTicks)), beat = (t / (4 * static_cast<i32>(kTicks))) % 4;
    i32 v = velocity;
    if (in_beat < static_cast<i32>(kTicks) / 2 + 8) v += beat == 0 ? 10 : beat == 2 ? 5 : 2;
    else if (in_beat >= 2 * static_cast<i32>(kTicks) && in_beat < 2 * static_cast<i32>(kTicks) + 20) v -= 2;
    else v -= 9;
    static const i8 kSwell[4] = {-3, 1, 6, 2};
    v += kSwell[((c.at.section_bar % 4) + 4) % 4];
    v += (tick * 4) / static_cast<i32>(kBarTicks) - 1;  // a slight rise across the bar
    switch (c.at.section) {
    case kIntro: v -= 14; break;
    case kSoft: v -= 7; break;
    case kHook: v += 9; break;
    case kBreak: v -= 12; break;
    case kOutro: v -= 10 + 6 * c.at.section_bar; break;
    default: break;
    }
    if (c.at.section_bar == c.at.section_bars - 1 && (c.at.next_section == kBreak || c.at.next_section == kOutro))
        v -= (tick * 10) / static_cast<i32>(kBarTicks);
    if (pitch > 72) v -= (pitch - 72) / 4;
    v += static_cast<i32>(pick(hash(c.bh, 0x7e1, c.lane_index, static_cast<u32>(tick * 131 + pitch)), 11)) - 5;
    return clampi(v, 8, 127);
}

// Adds a note `tick` ticks into the bar, with swing on odd steps already in.
// Kit 046: a drum hit (`id` a key map voice) takes no octave, transpose or
// fold; the control plays it on the pad its voice maps to.
inline void emit(Context& c, i32 tick, i32 pitch, i32 velocity, i32 length, u8 voice = kMelodic, u8 id = kMelodic) {
    const Lane& lane = *c.lane;
    tick = clampi(tick, 0, kBarTicks - 1);
    if (voice == kMelodic) pitch += lane.main[kOct] * 12;
    if (id == kMelodic) pitch = fold(pitch + lane.route[kXpose], lane.route[kLow], lane.route[kHigh]);
    if (pitch < 0 || c.out->count >= kEventCapacity) return;
    // The lane's density thins notes off the downbeat below its centre.
    const i32 dens = lane.main[kDens];
    if (tick > 0 && dens < 50 && chance(hash(c.bh, 0xd0, c.lane_index, static_cast<u32>(tick * 131 + pitch)), q16(50 - dens, 50))) return;
    if (voice == kMelodic) velocity = human(c, tick, pitch, velocity);
    velocity = round_div(velocity * (35 + lane.main[kVel] * 65 / 100), 87);
    Event& e = c.out->events[c.out->count++];
    e.tick = static_cast<u16>(tick);
    e.length = static_cast<u16>(clampi(length, 2, 4 * kBarTicks));
    e.lane = static_cast<u8>(c.lane_index);
    e.pitch = static_cast<u8>(pitch);
    e.velocity = static_cast<u8>(clampi(velocity, 1, 127));
    e.voice = id != kMelodic ? id : voice;
}

inline i32 jitter(u32 h, i32 span) { return static_cast<i32>(pick(h, static_cast<u32>(2 * span + 1))) - span; }
inline i32 lazy(const Context& c) { return c.g->v[kLazy]; }  // 0..100

// Feel: where a part sits against the swung grid, in tenths of a ms, so the
// lay-back is the same in ms at any tempo. `lay` is the mean offset, `drift`
// the most a hit wanders either side of it. See feel-notes for the sources.
struct Feel { i32 lay, drift; };
enum FeelPart { kFeelKick, kFeelSnare, kFeelGhost, kFeelHat, kFeelTom, kFeelKeys, kFeelBass, kFeelMelody, kFeelTexture };
const i32 kFeelMost = 600;  // no offset beyond 60 ms either way
inline Feel feel(const Context& c, u32 part) {
    const i32 L = lazy(c);
    const bool d = c.tune.beat.classic == kLazyClassic;
    Feel f = {0, 0};
    switch (part) {
    case kFeelKick: f = {d ? 0 : -L / 2, d ? 80 : 15}; break;            // on the grid or a hair early
    case kFeelSnare: f = {L * 4 + (d ? 150 : 0), 30}; break;            // 18 ms late at the default
    case kFeelGhost: f = {L * 2 + (d ? 100 : 0), 50}; break;            // on top of the measured late ghosts
    case kFeelHat: f = {L / 2 + (d ? 40 : 0), 20 + L + (d ? 60 : 0)}; break;  // light drift around the swing
    case kFeelTom: f = {L * 2, 40}; break;
    case kFeelKeys: f = {L * 3, 20 + L}; break;                         // chords strummed late and loose
    case kFeelBass: f = {L * 3 / 2, 20}; break;                         // a touch behind the kick
    case kFeelMelody: f = {L * 3, 30 + L}; break;
    default: f = {L * 2, 40}; break;
    }
    f.lay = clampi(f.lay, -kFeelMost, kFeelMost);
    f.drift = clampi(f.drift, 0, kFeelMost - (f.lay < 0 ? -f.lay : f.lay));
    return f;
}
// Tenths of a ms to ticks (96 a beat) at the bar's tempo, rounded.
inline i32 ms_ticks(const Context& c, i32 ms_x10) {
    const i32 n = ms_x10 * c.bpm_x10 * 96;
    return (n >= 0 ? n + 3000000 : n - 3000000) / 6000000;
}
// A step's tick with swing and its part's feel.
inline i32 step_tick(const Context& c, i32 step, u32 salt, Feel f) {
    const i32 t = step * static_cast<i32>(kTicks) + (step & 1 ? c.tune.swing : 0);
    return t + ms_ticks(c, f.lay + (f.drift ? jitter(hash(c.bh, salt, static_cast<u32>(step)), f.drift) : 0));
}

// Drum voices: kick, snare, clap, rim, closed and open hat, high and low tom.
enum DrumVoice { kKick, kSnare, kClap, kRim, kHat, kOpen, kTom, kFloor };
// XY follows a kit's keys from note 53.
static const u8 kDrumNotes[8] = {53, 54, 58, 59, 61, 62, 55, 57};
// Kit 046: kDrumNotes and kPercNotes stay as the hash inputs (so groove and
// velocity are kit 045's); each hit carries its key map voice instead.
static const u8 kDrumIds[8] = {kVKick, kVSnare, kVClap, kVRim, kVHat, kVOpen, kVTomHi, kVTomLo};

inline i32 drum_level(u32 section) {
    return section == kSoft ? 1 : section == kMain ? 2 : section == kHook ? 3 : 0;
}

inline void hit(Context& c, i32 step, u32 voice, i32 velocity, Feel late) {
    const u32 h = hash(c.bh, 0xd1, static_cast<u32>(step), voice);
    emit(c, step_tick(c, step, 0xd2 + voice, late), kDrumNotes[voice], velocity + jitter(h, 6), 6 * kTicks, static_cast<u8>(voice), kDrumIds[voice]);
}

// The kick this bar plays: the groove's, or its alternate for variation, the
// same pattern of bars all through a section.
inline u16 bar_kick(const Tune& t, i32 sb) {
    const bool alt = (t.alt_mode == 1 && (sb & 1)) || (t.alt_mode == 2 && (sb & 3) == 3);
    return alt ? t.beat.kick_alt : t.beat.kick;
}

// A drum hit with the measured timing of its step (hundredths of a 16th
// against the hats) plus the lazy offset, and a velocity drawn around the
// measured mean with the measured spread.
inline void hit_data(Context& c, i32 step, u32 voice, i32 velocity, i32 spread, i32 late_pct, Feel late) {
    const u32 h = hash(c.bh, 0xd1, static_cast<u32>(step), voice);
    const i32 tick = step_tick(c, step, 0xd2 + voice, late) + late_pct * static_cast<i32>(kTicks) / 100;
    const i32 v = velocity + (jitter(h, spread) + jitter(hash(h, 1), spread)) / 3;
    emit(c, tick, kDrumNotes[voice], clampi(v, 1, 127), 6 * kTicks, static_cast<u8>(voice), kDrumIds[voice]);
}

// A fill from the measured fill bars: from step `from` on, snare, tom and kick
// hits at the measured odds and velocities, toms running high to low.
inline void fill(Context& c, i32 from, Feel late) {
    const u32 h = hash(c.bh, 0xf1);
    i32 placed = 0;
    for (i32 st = from; st < 16; ++st) {
        const u32 su = static_cast<u32>(st);
        const i32 vel = clampi(gmd::kFillVel[st] + (st - from) * 2, 40, 120);
        if (odds(hash(h, 3, su), gmd::kFillTom[st])) { hit_data(c, st, st - from < (16 - from) / 2 ? kTom : kFloor, vel, 10, 0, late); ++placed; }
        else if (odds(hash(h, 4, su), gmd::kFillSnare[st]) || (st == 15 && !placed)) { hit_data(c, st, kSnare, vel, 10, gmd::kSnareLate[st], late); ++placed; }
        if (odds(hash(h, 5, su), gmd::kFillKick[st])) hit_data(c, st, kKick, vel, 10, gmd::kKickLate[st], feel(c, kFeelKick));
    }
}

inline i32 kick_velocity(i32 s) { return clampi(gmd::kKickVel[s] * 3 / 2, 40, 120); }

inline void drums(Context& c) {
    const i32 level = drum_level(c.at.section) * c.g->v[kDrums] / 50;  // 0..6 by the drums control
    const i32 sb = c.at.section_bar;
    if (level <= 0) {
        // A long break's last bar counts the band back in on a soft hat.
        if (c.at.section == kBreak && c.g->v[kDrums] > 30 && c.at.section_bars >= 4 && sb == c.at.section_bars - 1)
            for (i32 s = 0; s < 16; s += 4) hit(c, s, kHat, 40, feel(c, kFeelHat));
        return;
    }
    const Groove& gr = c.tune.beat;
    const i32 E = c.g->v[kEnergy];
    const Feel kf = feel(c, kFeelKick), sf = feel(c, kFeelSnare), gf = feel(c, kFeelGhost), hf = feel(c, kFeelHat);
    const bool last = sb == c.at.section_bars - 1;
    const bool phrase_end = (sb % 8) == 7 || (last && c.at.next_section != c.at.section);
    // Fills: always into a new section, and at phrase ends at the measured
    // rate of fill bars (one bar in eight carries them all).
    const bool do_fill = phrase_end && c.g->v[kDrums] > 0 &&
                         ((last && c.at.next_section != c.at.section) || chance(hash(c.tune.seed, 0xf2, static_cast<u32>(sb)), clampi(static_cast<i32>(gmd::kFillBars) * 8 + c.tune.fill_rate * 6000, 0, 65535)));
    const i32 fill_from = do_fill ? (hash(c.bh, 0xf0) >> 31 ? 8 : 12) : 16;
    const u16 kick = bar_kick(c.tune, sb);
    const bool soft = level == 1;
    for (i32 s = 0; s < 16; ++s) {
        const u32 bit = 1u << s, su = static_cast<u32>(s);
        const bool in_fill = s >= fill_from;
        if ((kick & bit) && !in_fill) {
            if (!soft || s == 0 || (s >= 8 && chance(hash(c.tune.seed, 0xa0, su), 30000)))
                hit_data(c, s, kKick, kick_velocity(s), gmd::kKickSpread, gmd::kKickLate[s], kf);
        }
        if (gr.snare & bit) {
            const bool anchor = s == 4 || s == 12 || (gr.half && s == 8);
            if (anchor || !in_fill) {
                if (soft) hit_data(c, s, kRim, 84, 8, gmd::kSnareLate[s], sf);
                else hit_data(c, s, kSnare, anchor ? clampi(gmd::kSnareVel[s], 100, 124) : gmd::kSnareVel[s] * 4 / 5, gmd::kSnareSpread / 2, gmd::kSnareLate[s], sf);
            }
        } else if (!in_fill && (gr.ghosts & bit) && !soft &&
                   chance(hash(c.bh, 0xa1, su), q16(55 + E * 4 / 10, 100))) {
            hit_data(c, s, kSnare, gmd::kGhostVel[s] + 8, gmd::kGhostSpread, gmd::kGhostLate[s], gf);
        }
        if (in_fill && s > fill_from + 1) continue;
        bool hat = (gr.hats & bit) != 0;
        if (!hat && level >= 3 && (s & 1) && odds(hash(c.bh, 0xa3, su), static_cast<u8>(gmd::kHat[s] * E / 400))) hat = true;
        if (soft && (s & 3) != 0) hat = false;
        if (hat && !chance(hash(c.bh, 0xa4, su), 4000)) {
            const i32 accent = c.tune.hat_accent == 1 && (s & 3) == 2 ? 8 : 0;
            hit_data(c, s, kHat, clampi(gmd::kHatVel[s] * 4 / 5 + accent, 24, 110), gmd::kHatSpread / 2, gmd::kHatLate[s], hf);
        }
        if ((gr.open & bit) && (sb & 1)) hit_data(c, s, kOpen, 70, 8, gmd::kHatLate[s], hf);
    }
    // A new phrase opens with an open hat for a crash.
    if ((sb % 8 == 0 && sb > 0) || (sb == 0 && c.at.section == kHook)) hit(c, 0, kOpen, 84, kf);
    if (do_fill) fill(c, fill_from, feel(c, kFeelTom));
}

// Voicings: rootless (3rd, 7th, extension or 5th, 5th) and led smoothly: each
// tone moves to the octave nearest the previous chord's matching tone.
inline void base_voicing(const Tune& t, u8 chord, i32 center, u32 count, i32* notes) {
    const i32 root = t.key + chord_root(chord);
    const i8* q = kQualityTones[chord_quality(chord)];
    const i32 tones[4] = {q[0], q[2], q[3] ? q[3] : q[1], q[1]};
    for (u32 i = 0; i < count; ++i) {
        i32 n = root + tones[i];
        while (n < center - 6) n += 12;
        while (n >= center + 6) n -= 12;
        notes[i] = n;
    }
}
inline void sort_notes(i32* notes, u32 count) {
    for (u32 i = 1; i < count; ++i)
        for (u32 j = i; j > 0 && notes[j - 1] > notes[j]; --j) { const i32 x = notes[j]; notes[j] = notes[j - 1]; notes[j - 1] = x; }
}
inline u32 voicing(const Tune& t, u8 chord, u8 before, i32 center, u32 count, i32* notes) {
    i32 prev[4];
    base_voicing(t, before, center, count, prev);
    base_voicing(t, chord, center, count, notes);
    for (u32 i = 0; i < count; ++i) {
        i32 n = notes[i];
        while (n < prev[i] - 6) n += 12;
        while (n > prev[i] + 6) n -= 12;
        if (n < center - 9) n += 12;
        if (n > center + 9) n -= 12;
        notes[i] = n;
    }
    sort_notes(notes, count);
    return count;
}
inline u8 chord_before(const Tune& t, u32 sec, i32 sb, u32 half) {
    return half ? chord_of(t, sec, sb, 0) : chord_of(t, sec, sb - 1, 1);
}

// Keys: lazily strummed chords on a comping rhythm invented per song and
// section. Kit 037: pushes are rarer and come and go by bar.
inline u16 comp_rhythm(const Tune& t, u32 sec) {
    const u32 h = hash(t.seed, 0xb5, sec == kHook);
    u16 r = 1;
    static const u8 kPushes[7] = {6, 10, 3, 9, 11, 14, 7};
    static const u8 kCount[5] = {0, 0, 1, 1, 2};
    const u32 n = kCount[pick(hash(h, 1), 5)];
    for (u32 i = 0; i < n; ++i) r = static_cast<u16>(r | 1u << kPushes[pick(hash(h, 2, i), 7)]);
    return r;
}

// A sounding keys note while a bar is laid out.
struct KeyNote { i32 pitch, on, velocity, voice; bool open; };

inline void keys(Context& c) {
    const u32 sec = c.at.section;
    if (sitting_out(c) & kOutKeys) return;
    const i32 lz = lazy(c), sb = c.at.section_bar;
    const u8 c0 = chord_of(c.tune, sec, sb, 0), c1 = chord_of(c.tune, sec, sb, 1);
    const bool split = c0 != c1;
    u16 rhythm = sec == kIntro || sec == kOutro || sec == kBreak ? 0x0001 : comp_rhythm(c.tune, sec);
    if (sec == kSoft) rhythm = static_cast<u16>(rhythm & 0x00ff ? rhythm & 0x00ff : 1);
    // A push sits out about half the bars, so the comp breathes.
    if (!chance(hash(c.bh, 0xb6), 34000)) rhythm = 1;
    if (split) rhythm = static_cast<u16>((rhythm & 0x00ff) | 0x0100);
    // The final outro bar is a held tonic.
    const bool closing = sec == kOutro && sb == c.at.section_bars - 1;
    const u32 dark = c.tune.dark;
    // Darker songs sit lower; some bars open the voicing as a drop 2.
    const i32 center = 62 + (c.tune.melody_low ? -2 : 1) - 2 * static_cast<i32>(dark);
    const bool drop = chance(hash(c.bh, 0xb7), dark ? 18000 : 8000);
    const bool plain_top = dark == 2 || (dark == 1 && chance(hash(c.bh, 0xb8), 32000));
    const Feel kf = feel(c, kFeelKeys);
    const i32 spread = ms_ticks(c, 30 + lz * 2);  // 3..23 ms between strummed notes
    // A note ends this far before the same pitch strikes again, so its
    // note-off always lands blocks before the next note-on.
    const i32 margin = clampi(ms_ticks(c, 250), 3, kTicks / 2);
    const i32 sway = ms_ticks(c, 2 * kf.drift + 50);
    KeyNote held[8];
    u32 count = 0;
    auto close = [&](u32 k, i32 end) {
        KeyNote& n = held[k];
        if (!n.open) return;
        n.open = false;
        emit(c, n.on, n.pitch, n.velocity, end - n.on);
    };
    i32 last_s = 0;
    u8 last_chord = 0xff;
    for (i32 s = 0; s < 16; ++s) {
        if (!(rhythm >> s & 1)) continue;
        const u32 half = s >= 8 ? 1 : 0;
        const u8 chord = closing ? tonic_chord(c.tune) : half ? c1 : c0;
        i32 next = 16;
        for (i32 t = s + 1; t < 16; ++t) if (rhythm >> t & 1) { next = t; break; }
        i32 notes[4];
        const u32 voiced = voicing(c.tune, chord, chord_before(c.tune, sec, sb, half), center, 4, notes);
        if (plain_top) {
            // The extension on top gives way to the root, a tone lower in colour.
            const i32 root = c.tune.key + chord_root(chord);
            for (u32 i = 0; i < voiced; ++i) {
                const i32 pc = ((notes[i] - root) % 12 + 12) % 12;
                if ((pc == 2 || pc == 5 || pc == 9 || pc == 1) && chord_quality(chord) != kDim7 && chord_quality(chord) != kSus7) {
                    i32 r = notes[i] - pc;
                    if (r < center - 9) r += 12;
                    notes[i] = r;
                }
            }
            sort_notes(notes, voiced);
        }
        if (drop && voiced == 4) { notes[2] -= 12; sort_notes(notes, voiced); }
        // One key per pitch: a doubled tone (a seventh chord's fifth, or a
        // root standing in for the extension) would strike the same key twice.
        u32 n = 1;
        for (u32 i = 1; i < voiced; ++i) if (notes[i] != notes[n - 1]) notes[n++] = notes[i];
        const bool push = s != 0 && s != 8 && chord == last_chord;
        const bool stab = push && next - s <= 4;
        const i32 base = (sec == kIntro || sec == kOutro ? 58 : sec == kBreak ? 62 : 70) - 3 * static_cast<i32>(dark);
        const i32 vel = base + (s == 0 ? 8 : 0) + jitter(hash(c.bh, 0xb0, static_cast<u32>(s)), 6) - (push ? 8 : 0);
        const i32 t0 = step_tick(c, s, 0xb1, kf);
        const i32 span = (s - last_s) * static_cast<i32>(kTicks);
        const i32 breath = clampi(span / 16, 6, kTicks / 2);
        // A push strikes only the top two voices over the held lower ones; a
        // new chord keeps its common tones ringing and lets the rest go just
        // before it.
        const u32 from = push && n > 2 ? n - 2 : 0;
        for (u32 k = 0; k < count; ++k) {
            if (!held[k].open) continue;
            bool keep = false;
            if (push) {
                keep = held[k].voice < static_cast<i32>(from);
            } else {
                for (u32 i = 0; i < n; ++i)
                    if (notes[i] == held[k].pitch) { keep = true; held[k].voice = static_cast<i32>(i); }
            }
            if (!keep) close(k, push ? t0 + held[k].voice * spread - margin : t0 - breath);
        }
        u32 kept = 0;
        for (u32 k = 0; k < count; ++k) if (held[k].open) held[kept++] = held[k];
        count = kept;
        for (u32 i = from; i < n && count < 8; ++i) {
            bool sounding = false;
            for (u32 k = 0; k < count; ++k) if (held[k].pitch == notes[i]) sounding = true;
            if (sounding) continue;
            // The top voices softer, more so in darker songs.
            const i32 v = vel + (i == 0 ? 2 : 0) - static_cast<i32>(i) * (dark ? 4 : 3);
            held[count++] = KeyNote{notes[i], t0 + static_cast<i32>(i) * spread, v, static_cast<i32>(i), true};
            if (stab) {
                const i32 room = step_tick(c, next, 0xb1, kf) + static_cast<i32>(i) * spread - margin - held[count - 1].on;
                close(count - 1, held[count - 1].on + clampi(clampi((next - s) * static_cast<i32>(kTicks) / 2, kTicks, 2 * kTicks), 2, room > 2 ? room : 2));
                --count;
            }
        }
        last_s = s;
        last_chord = chord;
    }
    // Everything still held rings to just before the next bar's downbeat.
    const i32 span = (16 - last_s) * static_cast<i32>(kTicks);
    const i32 end = kBarTicks + ms_ticks(c, kf.lay) - clampi(span / 16, 6, kTicks / 2) - (sway > 6 ? sway - 6 : 0);
    for (u32 k = 0; k < count; ++k) close(k, end);
}

// Bass: chord roots locked to the kick, with rests, fifths and octaves, and
// walk-ups or chromatic approaches into the next chord, all drawn per song
// and bar from rules.
inline void bass(Context& c) {
    const u32 sec = c.at.section;
    const i32 sb = c.at.section_bar;
    if (sec == kIntro || sec == kOutro) return;
    if (sec == kBreak && sb < c.at.section_bars - 1) return;
    if (sitting_out(c) & kOutBass) return;
    const u8 c0 = chord_of(c.tune, sec, sb, 0), c1 = chord_of(c.tune, sec, sb, 1);
    const i32 r0 = fold(c.tune.key + chord_root(c0), 36, 47), r1 = fold(c.tune.key + chord_root(c1), 36, 47);
    const u32 sh = hash(c.tune.seed, 0xc0);
    // The song's bass habit: sparse roots, kick lock, or kick lock with walks.
    const u32 habit = sec == kSoft || sec == kBreak ? 0 : 1 + pick(sh, 2);
    u16 on = 1;
    if (habit) {
        const u16 kick = bar_kick(c.tune, sb);
        for (u32 s = 1; s < 16; ++s)
            if ((kick >> s & 1) && chance(hash(sh, 1, s), 46000)) on = static_cast<u16>(on | 1u << s);
    } else if (chance(hash(sh, 2), 30000)) {
        on = 0x0101;
    }
    // A busy melody: the bass simplifies to roots on 1 (and 3).
    u32 busy = 0;
    for (u32 i = 0; i < 16; ++i) busy += c.melody_steps >> i & 1;
    const bool simple = busy >= 5;
    if (simple) on = static_cast<u16>((on & 0x0101) | 1);
    if (c0 != c1) on = static_cast<u16>(on | 0x0100);
    const u8 nc = chord_of(c.tune, sec, sb + 1, 0);
    const i32 target = fold(c.tune.key + chord_root(nc), 36, 47);
    // Into a new chord: a chromatic or scale approach on the last step, or a
    // walk up of two on steps 12 and 14.
    const bool moves = target != r1;
    u32 lead = 0;
    if (moves && !simple && habit) {
        const u32 x = pick(hash(c.bh, 0xc4), 4);
        lead = x == 0 ? 0 : x == 3 && habit == 2 ? 2 : 1;
    }
    if (lead == 1) on = static_cast<u16>((on & 0x3fff) | 0x4000);
    if (lead == 2) on = static_cast<u16>((on & 0x0fff) | 0x5000);
    for (i32 st = 0; st < 16; ++st) {
        if (!(on >> st & 1)) continue;
        i32 next = 16;
        for (i32 t = st + 1; t < 16; ++t) if (on >> t & 1) { next = t; break; }
        const i32 root = st >= 8 ? r1 : r0;
        i32 p = root;
        if (st != 0 && st != 8 && habit == 2 && chance(hash(c.tune.seed, 0xc3, static_cast<u32>(st)), 24000))
            p = root + (hash(c.tune.seed, 0xc5, static_cast<u32>(st)) >> 31 ? 7 : 12);
        if (lead == 1 && st == 14) p = target + (hash(c.bh, 0xc6) >> 31 ? 1 : -1);
        if (lead == 2 && (st == 12 || st == 14)) p = target + (target > r1 ? -1 : 1) * (st == 12 ? 4 : 2);
        const i32 vel = (st == 0 ? 96 : 82) + jitter(hash(c.bh, 0xc1, static_cast<u32>(st)), 6);
        // Roots near legato; walk-ups and approach pickups short; a root
        // before a rest of a beat or more lets go early so the gap is heard.
        const i32 span = (next - st) * static_cast<i32>(kTicks);
        const bool pickup = (lead == 1 && st == 14) || (lead == 2 && (st == 12 || st == 14));
        const i32 blen = pickup ? clampi(span * 2 / 3, kTicks / 2, span - 4) : span >= 8 * static_cast<i32>(kTicks) && chance(hash(c.bh, 0xc7, static_cast<u32>(st)), 26000) ? span * 5 / 8 : span - 6;
        emit(c, step_tick(c, st, 0xc2, feel(c, kFeelBass)), p, vel, blen);
    }
}

inline void pad(Context& c) {
    const u32 sec = c.at.section;
    if (sec == kMain || sec == kSoft) return;
    if (sitting_out(c) & kOutPad) return;
    const u8 c0 = chord_of(c.tune, sec, c.at.section_bar, 0);
    i32 notes[3];
    voicing(c.tune, c0, chord_of(c.tune, sec, c.at.section_bar - 1, 0), 72, 3, notes);
    const i32 vel = sec == kHook ? 44 : 52;
    // A chord that stays for the next bar ties over it: the even bar holds
    // two bars and the odd one adds nothing.
    const i32 sb = c.at.section_bar;
    const bool tied_in = (sb & 1) && sb > 0 && chord_of(c.tune, sec, sb - 1, 0) == c0 && chord_of(c.tune, sec, sb - 1, 1) == c0;
    if (tied_in) return;
    const bool ties = !(sb & 1) && sb + 1 < c.at.section_bars && chord_of(c.tune, sec, sb, 1) == c0 && chord_of(c.tune, sec, sb + 1, 0) == c0;
    const i32 len = (ties ? 2 * static_cast<i32>(kBarTicks) : static_cast<i32>(kBarTicks)) - 8;
    for (u32 i = 0; i < 3; ++i) emit(c, 2 + static_cast<i32>(i) * 9, notes[i], vel, len - static_cast<i32>(i) * 9);
}

// ---------------------------------------------------------------- melody
// Scales: ionian, aeolian, dorian.
static const u8 kScales[3][7] = {{0, 2, 4, 5, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 9, 10}};
inline i32 scale_note(const Tune& t, i32 degree) {
    const i32 o = floor_div(degree, 7);
    return t.key + kScales[t.mode][degree - 7 * o] + 12 * o;
}
// The chord tone nearest `n` (root, 3rd, 5th, 7th).
inline i32 snap(const Tune& t, u8 chord, i32 n) {
    const i32 root = t.key + chord_root(chord);
    const i8* q = kQualityTones[chord_quality(chord)];
    const i32 tones[4] = {0, q[0], q[1], q[2]};
    i32 best = n, distance = 99;
    for (u32 i = 0; i < 4; ++i)
        for (i32 o = -36; o <= 36; o += 12) {
            const i32 d = n - (root + tones[i] + o), a = d < 0 ? -d : d;
            if (a < distance || (a == distance && d > 0)) { distance = a; best = root + tones[i] + o; }
        }
    return best;
}

// A motif: up to 12 notes over 1 or 2 bars, steps 0..31 and scale degrees.
// Each note's articulation is part of the motif, so a repeat keeps its
// long and short notes: legato, held half its span, or a short clip.
enum Articulation { kLegato, kHalf, kClip };
struct Motif { u8 count, bars; u8 step[12]; i8 degree[12]; u8 art[12]; };

// Rhythm by rules: odds by metric weight (downbeats, beats, eighths, pushes),
// no more than two sixteenths in a row, two to six notes a bar, and the
// motif's last steps left open to breathe.
static const u8 kOnsetOdds[16] = {130, 18, 70, 40, 100, 20, 72, 46, 110, 18, 74, 42, 92, 20, 60, 30};
inline void motif_rhythm(u32 h, bool hook, i32 energy, Motif& m) {
    m.bars = static_cast<u8>(chance(hash(h, 0x31), hook ? 44000 : 30000) ? 2 : 1);
    const i32 span = 16 * m.bars, breath = m.bars == 2 ? 6 : 4;
    for (u32 tries = 0; tries < 10; ++tries) {
        m.count = 0;
        u32 run = 0, per_bar[2] = {0, 0};
        for (i32 s = 0; s < span - breath && m.count < 12; ++s) {
            const i32 odds = kOnsetOdds[s & 15] * (hook ? 290 : 250) + energy * 40;
            const bool on = run < 2 && chance(hash(h, 0x32, static_cast<u32>(s), tries), odds);
            if (on && ((s & 1) == 0 || run == 0)) {
                m.step[m.count++] = static_cast<u8>(s);
                ++per_bar[s / 16];
                run = (s & 1) ? run + 1 : 1;
            } else {
                run = 0;
            }
        }
        bool ok = per_bar[0] >= 2 && per_bar[0] <= 6;
        if (m.bars == 2) ok = ok && per_bar[1] >= 1 && per_bar[1] <= 5;
        if (ok) break;
    }
    if (m.count == 0) { m.step[0] = 0; m.step[1] = 6; m.count = 2; }
    // Articulation: the last note and notes on the beat lean long, offbeat
    // sixteenths lean short.
    for (u32 i = 0; i < m.count; ++i) {
        const u32 x = pick(hash(h, 0x34, i), 100);
        const bool off16 = m.step[i] & 1, beat = (m.step[i] & 3) == 0;
        m.art[i] = static_cast<u8>(i + 1 == m.count ? kLegato : off16 ? (x < 60 ? kClip : kHalf) : beat ? (x < 60 ? kLegato : x < 85 ? kHalf : kClip) : (x < 40 ? kLegato : x < 70 ? kHalf : kClip));
    }
}

// Pitch by rules: mostly steps, some repeats, a skip or leap now and then,
// a leap turns back by step, a contour peak, and the last note lands on a
// stable tone (1, 3 or 5).
inline void motif_pitch(u32 h, bool hook, Motif& m) {
    const i32 peak = static_cast<i32>(pick(hash(h, 0x40), m.count));
    i32 d = 3 + static_cast<i32>(pick(hash(h, 0x41), 3)) + (hook ? 2 : 0);
    i32 last_move = 0;
    for (u32 i = 0; i < m.count; ++i) {
        if (i > 0) {
            const u32 x = pick(hash(h, 0x42, i), 100);
            i32 move;
            const i32 dir = static_cast<i32>(i) <= peak ? 1 : -1;
            if (last_move >= 3 || last_move <= -3) move = last_move > 0 ? -1 : 1;
            else if (x < 55) move = dir;
            else if (x < 70) move = 0;
            else if (x < 82) move = -dir;
            else if (x < 93) move = 2 * dir;
            else move = 3 * dir + (x & 1) * dir;
            d += move;
            last_move = move;
        }
        d = clampi(d, 1, 11);
        m.degree[i] = static_cast<i8>(d);
    }
    // Land on the nearest stable degree.
    i32 e = m.degree[m.count - 1];
    const i32 r = ((e % 7) + 7) % 7;
    if (r == 1 || r == 3) e -= 1;
    else if (r == 5) e += hash(h, 0x43) >> 31 ? -1 : 2;
    else if (r == 6) e += 1;
    m.degree[m.count - 1] = static_cast<i8>(clampi(e, 0, 11));
}

inline void make_motif(u32 h, bool hook, i32 energy, Motif& m) {
    motif_rhythm(h, hook, energy, m);
    motif_pitch(h, hook, m);
}

// Development, per slot of an 8 bar phrase: statement, repeat, answer (same
// rhythm, the end turned toward home), sequence up or down, displacement by
// an eighth, fragment, or a rest; the last slot is a cadence on the tonic.
enum Develop { kStatement, kAnswer, kSequenceUp, kSequenceDown, kDisplace, kFragment, kRest, kCadence };
inline u32 develop_op(const Tune& t, u32 sec, u32 occurrence, u32 slot, u32 slots) {
    if (slot == 0) return kStatement;
    if (slot + 1 == slots) return kCadence;
    if (sec == kHook && slot == slots / 2) return kStatement;  // the hook comes back inside its phrase
    const u32 h = hash(t.seed, 0x50, sec * 16 + (sec == kHook ? 0 : occurrence), slot);
    const u32 x = pick(h, 100);
    if (sec != kHook && slots > 2 && x < 12) return kRest;
    return x < 30 ? kAnswer : x < 46 ? kSequenceUp : x < 58 ? kSequenceDown : x < 72 ? kDisplace : x < 86 ? kFragment : kStatement;
}

inline void melody(Context& c) {
    const u32 sec = c.at.section;
    const i32 amount = c.g->v[kMelody];
    if (amount <= 0 || sec == kIntro) return;
    const i32 sb = c.at.section_bar, p8 = sb % 8;
    if (sec == kSoft && (p8 & 2)) return;
    if (sec == kBreak && (p8 >= 2 || amount < 40)) return;
    if (sec == kOutro && (sb >= 1 || amount < 50)) return;
    if (sitting_out(c) & kOutMelody) return;
    const bool hook = sec == kHook;
    Motif m;
    make_motif(hash(c.tune.seed, hook ? 0x60 : 0x61), hook, c.g->v[kEnergy], m);
    const u32 slots = 8u / m.bars, slot = static_cast<u32>(p8) / m.bars;
    u32 op = develop_op(c.tune, sec, c.at.occurrence, slot, slots);
    if (sec == kBreak || sec == kOutro) op = kFragment;
    if (sec == kMain && amount < 35 && slot + 1 == slots) op = kRest;
    if (op == kRest) return;
    const i32 offset = (p8 % m.bars) * 16;  // which bar of the motif this is
    i32 shift = op == kSequenceUp ? 1 + static_cast<i32>(c.tune.seed >> 31) : op == kSequenceDown ? -1 - static_cast<i32>(c.tune.seed >> 30 & 1) : 0;
    const i32 move = op == kDisplace ? 2 : 0;
    const i32 span = 16 * m.bars;
    i32 steps[12], degrees[12], arts[12], count = 0;
    for (u32 i = 0; i < m.count; ++i) {
        i32 s = m.step[i] + move, d = m.degree[i] + shift;
        if (s >= span) continue;
        if ((op == kFragment || op == kCadence) && m.step[i] >= span / 2) continue;
        if (op == kAnswer && i >= m.count / 2 && i > 0) d = m.degree[i - 1] + shift - (m.degree[i] - m.degree[i - 1]);
        steps[count] = s;
        arts[count] = m.art[i];
        degrees[count++] = d;
    }
    if (count == 0) return;
    // Answers and cadences end at home: an answer on 3 or 5, a cadence on 1.
    if (op == kCadence || op == kFragment) {
        const i32 e = degrees[count - 1], r = ((e % 7) + 7) % 7;
        degrees[count - 1] = e - r + (r > 3 ? 7 : 0);
    } else if (op == kAnswer) {
        const i32 e = degrees[count - 1], r = ((e % 7) + 7) % 7;
        degrees[count - 1] = e - r + (r <= 3 ? 2 : 4);
    }
    const i32 low = c.tune.melody_low ? 62 : 66;
    const bool moves = chord_of(c.tune, sec, sb, 0) != chord_of(c.tune, sec, sb, 1);
    const bool last_slot_bar = (op == kCadence || op == kFragment) && (p8 % m.bars) == m.bars - 1;
    for (i32 i = 0; i < count; ++i) {
        const i32 s = steps[i] - offset;
        if (s < 0 || s >= 16) continue;
        // The melody gives way when the chord moves mid bar.
        if (moves && s == 8) continue;
        c.melody_steps = static_cast<u16>(c.melody_steps | 1u << s);
        const u8 chord = chord_of(c.tune, sec, sb, s >= 8 ? 1 : 0);
        i32 pitch = scale_note(c.tune, clampi(degrees[i], -2, 14));
        // Strong beats sit on chord tones.
        if ((s & 3) == 0 && !chord_tone(c.tune.key, chord, pitch, false)) pitch = snap(c.tune, chord, pitch);
        pitch = fold(pitch, low, low + 17);
        const i32 next = i + 1 < count ? steps[i + 1] - offset : 16 + (last_slot_bar ? 8 : 2);
        const i32 span = (next - s) * static_cast<i32>(kTicks);
        i32 len = arts[i] == kClip ? kTicks * 3 / 4 : arts[i] == kHalf ? span / 2 : span - 8;
        if (i + 1 == count && last_slot_bar) len = span - 8;  // a cadence rings out
        len = clampi(len, kTicks / 2, 8 * static_cast<i32>(kTicks));
        const i32 vel = (s == 0 ? 90 : (s & 3) == 0 ? 84 : 72) + (hook ? 6 : 0) + jitter(hash(c.bh, 0xe0, static_cast<u32>(s)), 7);
        emit(c, step_tick(c, s, 0xe1, feel(c, kFeelMelody)), pitch, vel, len);
    }
}

// Texture: a high chord tone or two, as the record's dust, only where the
// melody rests.
inline void texture(Context& c) {
    const u32 sec = c.at.section;
    if (sec == kMain || (sitting_out(c) & kOutTexture)) return;
    for (u32 i = 0; i < 2; ++i) {
        if (!chance(hash(c.bh, 0xf8, i), sec == kHook ? 22000 : 34000)) continue;
        const i32 s = 2 + static_cast<i32>(pick(hash(c.bh, 0xf9, i), 13));
        if (c.melody_steps >> (s & ~7) & 0xff) continue;
        const u8 chord = chord_of(c.tune, sec, c.at.section_bar, s >= 8 ? 1 : 0);
        i32 notes[4];
        base_voicing(c.tune, chord, 84, 4, notes);
        emit(c, step_tick(c, s, 0xfa, feel(c, kFeelTexture)), notes[pick(hash(c.bh, 0xfb, i), 4)], 46, 6 * kTicks);
    }
}

// Perc: sparse hand percussion around the kit (shaker, rim, clap, perc and
// toms from a kit's keys), off the kick and backbeat so it never doubles
// lane 1. It drops in and out by four bars and changes its pattern per two.
// Kit 042: back to kit 036's perc exactly (kit 039's denser entry, extra
// hits and louder velocities are undone).
static const u8 kPercNotes[6] = {60, 59, 58, 63, 55, 57};  // shaker, rim, clap, perc, tom, floor
static const u8 kPercIds[6] = {kVShaker, kVRim, kVClap, kVPerc, kVTomHi, kVTomLo};
inline void perc(Context& c) {
    const u32 sec = c.at.section;
    if (sec == kIntro || sec == kOutro) return;
    const u32 h4 = hash(c.tune.seed, 0x900, static_cast<u32>(c.at.part), static_cast<u32>(c.at.section_bar / 4));
    if (!chance(h4, sec == kHook ? 46000 : sec == kSoft ? 18000 : 30000)) return;
    const u32 h = hash(c.tune.seed, 0x901, static_cast<u32>(c.at.part), static_cast<u32>(c.at.section_bar / 2));
    const u16 busy = static_cast<u16>(bar_kick(c.tune, c.at.section_bar) | 0x1111);  // kick, and every beat
    const u32 voice = pick(hash(h, 1), 6), other = pick(hash(h, 2), 6);
    u32 placed = 0;
    for (u32 s = 1; s < 16 && placed < 5; ++s) {
        if (busy >> s & 1) continue;
        if (!chance(hash(h, 3, s), s & 1 ? 9000 : 20000)) continue;
        const u32 v = chance(hash(h, 4, s), 22000) ? other : voice;
        const i32 vel = 46 + static_cast<i32>(pick(hash(c.bh, 0x902, s), 24));
        emit(c, step_tick(c, static_cast<i32>(s), 0x903, feel(c, kFeelTom)), kPercNotes[v], vel, 3 * kTicks, kRim, kPercIds[v]);
        ++placed;
    }
}

// Counter: in the hook (the B section) only, an answer to the melody in
// its rests, a third or sixth under the melody's register on chord tones,
// held long, on alternate two bar slots. Kit 039: the hook's first such slot
// always answers and later ones mostly do, and a slot where the melody
// leaves no room still gets one soft held note under it.
inline void counter(Context& c) {
    const u32 sec = c.at.section;
    if (sec != kHook || c.g->v[kMelody] <= 0) return;
    const i32 sb = c.at.section_bar;
    if (!((sb / 2) & 1)) return;
    if (sb / 2 != 1 && !chance(hash(c.tune.seed, 0x910, c.at.occurrence, static_cast<u32>(sb / 2)), 52000)) return;
    const u32 h = hash(c.tune.seed, 0x911, static_cast<u32>(sb & 1));
    const i32 low = c.tune.melody_low ? 55 : 59;
    i32 d = 2 + static_cast<i32>(pick(hash(h, 1), 4));
    u32 placed = 0;
    for (i32 s = 0; s < 16 && placed < 4; s += 2) {
        if (c.melody_steps >> s & 3) continue;
        if (!chance(hash(h, 2, static_cast<u32>(s)), s % 4 == 0 ? 40000 : 20000)) continue;
        i32 next = 16;
        for (i32 t = s + 2; t < 16; t += 2) if (c.melody_steps >> t & 3) { next = t; break; }
        const u8 chord = chord_of(c.tune, sec, sb, s >= 8 ? 1 : 0);
        i32 pitch = snap(c.tune, chord, scale_note(c.tune, d));
        pitch = fold(pitch, low, low + 14);
        const i32 span = (next - s) * static_cast<i32>(kTicks);
        const i32 len = clampi(span - 10, kTicks, 6 * static_cast<i32>(kTicks));
        emit(c, step_tick(c, s, 0x912, feel(c, kFeelMelody)), pitch, 62 + static_cast<i32>(pick(hash(h, 3, static_cast<u32>(s)), 12)), len);
        d += (hash(h, 4, static_cast<u32>(s)) >> 31) ? -1 : 1;
        ++placed;
        s = next - 2 > s ? next - 2 : s;
    }
    if (!placed && !(sb & 1)) {
        const u8 chord = chord_of(c.tune, sec, sb, 1);
        const i32 pitch = fold(snap(c.tune, chord, scale_note(c.tune, d)), low - 5, low + 9);
        emit(c, step_tick(c, 8, 0x913, feel(c, kFeelMelody)), pitch, 56, 6 * static_cast<i32>(kTicks));
    }
}

// The take a play start draws: the saved seed and where in the transport it began.
inline u32 take_of(u32 seed, u32 plays, u32 entropy) { return hash(seed, plays, entropy, 0x7a6e); }

inline void generate(const Song& song, const Globals& globals, u32 take, i32 since, Bar& out, u32 bpm_x10 = 850) {
    out.count = 0;
    if (since < 0) return;  // the rest of a bar before a reroll or jump lands
    Context c;
    c.song = &song;
    c.g = &globals;
    c.out = &out;
    c.bpm_x10 = clampi(static_cast<i32>(bpm_x10 ? bpm_x10 : 850), 400, 2400);
    locate(take, globals, since, song.frozen_at, c.at);
    make_tune(take, c.at.number, globals, c.tune);
    c.bh = hash(c.tune.seed, static_cast<u32>(c.at.bar), 0xba5);
    c.melody_steps = 0;
    // The melody first, so the others can answer it.
    for (u32 l = 0; l < kLanes; ++l) {
        c.lane_index = l;
        c.lane = &song.lanes[l];
        if (c.lane->main[kRoleSlot] == kLead) melody(c);
    }
    for (u32 l = 0; l < kLanes; ++l) {
        c.lane_index = l;
        c.lane = &song.lanes[l];
        switch (c.lane->main[kRoleSlot]) {
        case kDrum: drums(c); break;
        case kBass: bass(c); break;
        case kChord: keys(c); break;
        case kPad: pad(c); break;
        case kArp: texture(c); break;
        case kPerc: perc(c); break;
        case kCounter: counter(c); break;
        default: break;
        }
    }
    // In tick order, so playback finds each note once.
    for (u32 i = 1; i < out.count; ++i)
        for (u32 j = i; j > 0 && out.events[j - 1].tick > out.events[j].tick; --j) {
            const Event e = out.events[j];
            out.events[j] = out.events[j - 1];
            out.events[j - 1] = e;
        }
}
}

namespace fmconductor {
// Kit 046: the pad a drum or perc hit plays, from the project's key map.
inline u32 drum_key(const Song& song, const Event& e) {
    return e.voice < kKeyVoices ? song.keys[e.voice] : e.pitch;
}
}
