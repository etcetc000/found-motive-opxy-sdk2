#pragma once
#include <opxy/core/Types.hpp>

// Guitar strum patterns (kit 016), in 96 ticks per quarter note. Original
// patterns. MIT, copyright 2026 Open-XY contributors.
namespace guitar {
// Stroke kinds: a full down strum, an up strum on the top strings, a light
// down strum on the top strings, a muted chuck down and up, the bass string
// alone, and single strings for arpeggios (kArp + string index from the lowest
// string the chord plays).
enum Kind : opxy::u8 { kDown, kUp, kLight, kMute, kMuteUp, kBass, kArp = 8, kTop = 16 };
// Fingerpicking shorthand: thumb on the root (P), the next bass strings up (B2,
// B3), fingers on the top three strings (A top, M, I).
const opxy::u8 P = kArp, B2 = kArp + 1, B3 = kArp + 2, A = kTop, M = kTop + 1, I = kTop + 2;
struct Event { opxy::u16 tick; opxy::u8 kind, vel; signed char push; };  // push: ms early (-) or late (+)
struct Pattern { opxy::u16 first, count, length; };
static const Event kEvents[] = {
    // 0 folk 8ths: D . D U . U D U; the up before beat 3 and the last up push forward
    {0, kDown, 225, 0}, {96, kDown, 185, 0}, {144, kUp, 110, 4}, {240, kUp, 135, -3}, {288, kDown, 200, 0},
    {336, kUp, 120, -5},
    // 1 ballad (two bars): bass, long down strums, a soft up lift; the bar-2 backbeat leads
    {0, kBass, 205, 0}, {48, kLight, 120, 5}, {96, kDown, 200, 0}, {240, kUp, 95, 4}, {288, kDown, 170, 0},
    {336, kUp, 110, -5}, {384, kBass, 200, 0}, {432, kLight, 115, 5}, {480, kDown, 210, 0},
    {576, kDown, 165, 0}, {672, kUp, 105, 3}, {720, kUp, 90, -6},
    // 2 island: D chuck U . U chuck U; chucks a hair behind
    {0, kDown, 210, 0}, {96, kMute, 205, 2}, {144, kUp, 120, 4}, {240, kUp, 140, -3}, {288, kMute, 200, 2},
    {336, kUp, 125, -5},
    // 3 neo-soul: soft syncopated sixteenths, ghosted ups, the lights pushed
    {0, kDown, 185, 0}, {72, kUp, 90, 5}, {120, kLight, 150, -4}, {168, kUp, 80, 5}, {192, kMute, 125, 2},
    {240, kUp, 105, -2}, {264, kLight, 155, -4}, {312, kUp, 80, 4}, {360, kUp, 115, -6},
    // 4 reggaeton (dembow): 3+3+2 on the sixteenths, the ups pushing
    {0, kDown, 215, 0}, {72, kUp, 175, -3}, {144, kMute, 150, 2}, {192, kDown, 205, 0}, {264, kUp, 170, -3},
    {336, kMute, 150, 2},
    // 5 waltz-ish: bass, light, light in 3/4
    {0, kBass, 205, 0}, {96, kLight, 140, 4}, {192, kLight, 125, -2},
    // 6 pop 16ths: accents on the beats, chucks on 2 and 4, ghosted ups laid back
    {0, kDown, 220, 0}, {24, kUp, 70, 3}, {48, kDown, 125, 2}, {72, kUp, 95, -2}, {96, kMute, 195, 2},
    {120, kUp, 70, 3}, {144, kDown, 145, 1}, {168, kUp, 110, -3}, {192, kDown, 205, 0}, {216, kUp, 70, 3},
    {240, kDown, 120, 2}, {264, kUp, 95, -2}, {288, kMute, 195, 2}, {312, kUp, 70, 3}, {336, kDown, 140, 1},
    {360, kUp, 115, -5},
    // 7 slow arpeggio: bass, then up and back down the strings in eighths
    {0, kArp + 0, 205, 0}, {48, kArp + 2, 150, 3}, {96, kArp + 3, 155, 2}, {144, kArp + 4, 165, -2},
    {192, kArp + 5, 170, 0}, {240, kArp + 4, 150, 3}, {288, kArp + 3, 150, 2}, {336, kArp + 2, 140, -4},
    // 8 muted chuck: palm-muted strokes with an open strum on one
    {0, kDown, 200, 0}, {48, kMuteUp, 95, 3}, {96, kMute, 195, 2}, {144, kMuteUp, 100, -2},
    {192, kLight, 170, 0}, {240, kMuteUp, 95, 3}, {288, kMute, 200, 2}, {336, kMuteUp, 115, -5},
    // 9 single strum: one down strum when the key goes down or the chord changes
    {0, kDown, 215, 0},
    // 10 travis (two bars, swung 16ths): thumb on the grid; the top string carries the
    // melody, inner notes are quiet; pinches spread a little, notes before beats push
    {0, P, 150, 0}, {0, A, 165, 9}, {48, M, 85, 5}, {72, I, 62, -3}, {96, B3, 140, 0}, {144, A, 128, -4},
    {192, B2, 150, 0}, {216, M, 70, 6}, {240, I, 92, 4}, {288, B3, 138, 0}, {312, A, 112, -2},
    {336, M, 90, -5}, {360, I, 66, -7}, {384, P, 148, 0}, {384, M, 120, 10}, {432, A, 150, -3},
    {480, B3, 138, 0}, {504, I, 60, 5}, {528, M, 92, -2}, {576, B2, 150, 0}, {576, A, 170, 8},
    {624, I, 80, 5}, {648, M, 70, 2}, {672, B3, 138, 0}, {696, A, 118, -4}, {720, P, 110, -2},
    {720, M, 84, 7}, {744, I, 72, -6}, {756, M, 52, -6},
    // 11 ballad arpeggio (two bars): eighths with sixteenth motifs, the melody peaking on beat 2s
    {0, P, 150, 0}, {48, B3, 95, 4}, {96, I, 78, 6}, {120, M, 66, 3}, {144, A, 150, -4}, {192, M, 88, 5},
    {240, I, 80, 3}, {264, M, 62, -3}, {288, B3, 112, 0}, {336, I, 70, -6}, {384, P, 148, 0},
    {432, I, 74, 5}, {456, M, 62, 2}, {480, A, 165, -5}, {528, M, 86, 4}, {576, B2, 130, 0}, {600, I, 68, 4},
    {624, M, 84, 2}, {672, A, 132, -4}, {696, M, 60, 3}, {720, I, 76, -3}, {744, B3, 90, -7},
    // 12 folk roll (two bars, eighths): 3+3+2 rolls with a sixteenth ornament in bar 2
    {0, P, 150, 0}, {48, I, 72, 5}, {96, A, 145, -3}, {144, B3, 125, 0}, {192, I, 66, 6}, {240, A, 132, -2},
    {288, B2, 140, 0}, {336, M, 78, -6}, {384, P, 148, 0}, {432, A, 160, -4}, {456, M, 58, 2},
    {480, I, 68, 5}, {528, B3, 122, 0}, {576, A, 150, -3}, {624, I, 66, 6}, {672, B2, 138, 0},
    {720, M, 82, -5}, {744, A, 96, -8},
    // 13 p-i-m-a (two bars, eighths): thumb, index, middle, ring per half bar, a pinch and a
    // sixteenth ornament in bar 2
    {0, P, 150, 0}, {48, I, 68, 5}, {96, M, 84, 3}, {144, A, 140, -4}, {192, B3, 135, 0}, {240, I, 66, 6},
    {288, M, 86, 2}, {336, A, 120, -6}, {384, P, 148, 0}, {384, A, 158, 10}, {432, M, 80, 4},
    {480, I, 64, 5}, {528, M, 88, -3}, {576, B2, 140, 0}, {624, I, 66, 5}, {648, M, 54, 2},
    {672, A, 150, -4}, {720, B3, 110, 0}, {744, M, 70, -6},
    // 14 slow pick (two bars): sparse uneven phrases, every note left to ring
    {0, P, 145, 0}, {72, M, 78, 6}, {144, A, 140, -5}, {168, I, 58, 4}, {288, B3, 120, 0}, {336, M, 82, 5},
    {360, A, 96, -7}, {384, P, 140, 0}, {384, I, 72, 11}, {456, A, 150, -4}, {480, M, 70, 6},
    {600, B2, 118, 0}, {624, I, 66, 5}, {672, M, 84, 3}, {720, A, 104, -5}, {744, I, 56, -8},
    // Kit 030 genre patterns (original).
    // 15 pop 4a: straight eighths, down on the beats
    {0, kDown, 220, 0}, {48, kUp, 100, 3}, {96, kDown, 190, 0}, {144, kUp, 115, 2}, {192, kDown, 205, 0},
    {240, kUp, 105, 3}, {288, kDown, 190, 0}, {336, kUp, 120, -3},
    // 16 pop 4b: the anthem push, the last up leads into the bar
    {0, kDown, 225, 0}, {96, kDown, 185, 0}, {192, kDown, 200, 0}, {240, kUp, 120, 3}, {336, kUp, 140, -5},
    // 17 pop 4c: light lifts and a chuck on the backbeat
    {0, kDown, 220, 0}, {96, kLight, 130, 3}, {144, kUp, 100, 2}, {192, kMute, 200, 2}, {240, kUp, 110, -2},
    {288, kLight, 140, 2}, {336, kUp, 115, -4},
    // 18 pop 3a (3/4): down, down up, down up
    {0, kDown, 215, 0}, {96, kDown, 150, 0}, {144, kUp, 100, 3}, {192, kDown, 160, 0}, {240, kUp, 110, -3},
    // 19 pop 3b (3/4): bass first, then the strums
    {0, kBass, 210, 0}, {48, kLight, 110, 4}, {96, kDown, 170, 0}, {144, kUp, 105, 3}, {192, kDown, 165, 0},
    {240, kUp, 120, -4},
    // 20 rock 4a: driving down strokes, chucks between
    {0, kDown, 230, 0}, {48, kMute, 170, 1}, {96, kDown, 210, 0}, {144, kMute, 165, 1}, {192, kDown, 225, 0},
    {240, kMute, 170, 1}, {288, kDown, 210, 0}, {336, kDown, 180, -2},
    // 21 rock 4b: big backbeat with a chuck up
    {0, kDown, 235, 0}, {96, kMute, 200, 2}, {144, kUp, 130, 3}, {192, kDown, 215, 0}, {240, kDown, 160, 1},
    {288, kMute, 205, 2}, {336, kUp, 140, -4},
    // 22 rock 4c: sixteenth gallop
    {0, kDown, 230, 0}, {24, kMute, 140, 1}, {48, kMute, 150, 1}, {96, kDown, 210, 0}, {120, kMute, 140, 1},
    {144, kMute, 150, 1}, {192, kDown, 225, 0}, {216, kMute, 140, 1}, {240, kMute, 150, 1}, {288, kDown, 210, 0},
    {312, kUp, 130, 2}, {336, kDown, 190, 0}, {360, kUp, 140, -3},
    // 23 rock 3a (3/4): three hard downs, an up into the bar
    {0, kDown, 230, 0}, {96, kDown, 190, 0}, {192, kDown, 200, 0}, {240, kUp, 130, -3},
    // 24 rock 3b (3/4): downs with chucks between
    {0, kDown, 230, 0}, {48, kMute, 160, 1}, {96, kDown, 200, 0}, {144, kMute, 160, 1}, {192, kDown, 210, 0},
    {240, kUp, 140, -3},
    // 25 alt 4a (two bars): syncopated, the downs off the beat
    {0, kDown, 225, 0}, {72, kUp, 120, 3}, {144, kDown, 200, -3}, {240, kUp, 115, 2}, {288, kDown, 195, 0},
    {336, kUp, 120, -2}, {384, kDown, 220, 0}, {456, kUp, 110, 3}, {528, kDown, 205, -3}, {576, kMute, 180, 2},
    {624, kUp, 125, 2}, {672, kDown, 190, 0}, {720, kUp, 130, -5},
    // 26 alt 4b (two bars): quiet bar, loud bar
    {0, kLight, 140, 0}, {96, kLight, 110, 3}, {192, kLight, 135, 0}, {288, kLight, 115, 3}, {336, kUp, 90, -3},
    {384, kDown, 235, 0}, {432, kDown, 200, 0}, {480, kDown, 225, 0}, {528, kDown, 200, 0}, {576, kDown, 230, 0},
    {624, kDown, 205, 0}, {672, kDown, 225, 0}, {720, kUp, 150, -4},
    // 27 alt 4c: jangle sixteenths, missed strokes ride through
    {0, kDown, 210, 0}, {24, kUp, 90, 3}, {48, kDown, 120, 2}, {72, kUp, 120, -2}, {120, kUp, 110, 3},
    {144, kDown, 150, 1}, {168, kUp, 100, -2}, {192, kDown, 195, 0}, {216, kUp, 90, 3}, {264, kUp, 120, -2},
    {288, kDown, 160, 1}, {312, kUp, 95, 3}, {336, kDown, 130, 1}, {360, kUp, 125, -4},
    // 28 alt 3a (3/4): pushed lifts
    {0, kDown, 220, 0}, {72, kUp, 120, 3}, {144, kDown, 170, -2}, {192, kUp, 110, 2}, {240, kDown, 180, 0},
    {264, kUp, 120, -3},
    // 29 alt 3b (3/4, two bars): long and short, a chuck in bar 2
    {0, kDown, 225, 0}, {96, kUp, 110, 3}, {144, kDown, 160, 0}, {192, kUp, 120, -2}, {288, kDown, 205, 0},
    {336, kMute, 170, 2}, {384, kUp, 120, 3}, {480, kDown, 180, 0}, {528, kUp, 135, -4},
};
const opxy::u32 kPatternCount = 30, kFirstPicking = 10;
static const Pattern kPatterns[kPatternCount] = {
    {0, 6, 384}, {6, 12, 768}, {18, 6, 384}, {24, 9, 384}, {33, 6, 384},
    {39, 3, 288}, {42, 16, 384}, {58, 8, 384}, {66, 8, 384}, {74, 1, 384},
    {75, 29, 768}, {104, 22, 768}, {126, 18, 768}, {144, 19, 768}, {163, 16, 768},
    // kit 030
    {179, 8, 384}, {187, 5, 384}, {192, 7, 384}, {199, 5, 288}, {204, 6, 288},
    {210, 8, 384}, {218, 7, 384}, {225, 13, 384}, {238, 4, 288}, {242, 6, 288},
    {248, 13, 768}, {261, 13, 768}, {274, 14, 384}, {288, 6, 288}, {294, 9, 576},
};
const opxy::u32 kSingle = 9;
// Kit 030: the Pattern knob has 30 steps. The 15 old patterns sit on the even steps
// (a saved kit 029 value lands on the same pattern), the genre patterns on the odd ones.
inline opxy::u32 pattern_of_step(opxy::u32 s) { return (s & 1u) ? 15u + (s >> 1) : s >> 1; }
inline bool is_picking(opxy::u32 p) { return p >= kFirstPicking && p < 15u; }
}
