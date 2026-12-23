// Looper screen (Found Motive, private test 004d, "Four Rings" as 004b): one ring per Aux 5
// loop under each header column, drawn each frame from the latest audio snapshot.
// A ring shows its bar ticks, a playhead dot and a state symbol: dotted when empty, a
// dashed outline blinking on the beat when armed, a band filling clockwise while
// recording, a full band while playing, a thicker band where an overdub has written
// this pass, a dashed ring with a hollow playhead when muted, a square when stopped.
// Drawing only: retained, authored nodes moved, turned, repainted or parked off screen
// (docs/display.md); no mutable paths.
// 004d: the looper's state comes by one of two links. "fast" is the audio snapshot (the
// Looper screen's track stage copies the looper's mirror, the SDK carries it across);
// "card" is the looper's small state file on the card, read back by the looper extension
// on this board into looper_mirror::gui(). Fast wins while it moves; card otherwise. Two
// grey lines count each link so one look on the device says which one breaks. Angles are quantised to whole degrees so a slow
// loop redraws only when its playhead visibly moves; nothing changes at rest.
#include "display.h"

namespace loopview {
namespace detail {
namespace m = opxy::looper_mirror;
namespace L = layout;
using opxy::i32;
using opxy::u32;
enum Kind : u32 { kEmpty, kArmed, kRec, kPlay, kDub, kStop, kMuted };

inline u32 put(char* out, u32 n, const char* text) {
    for (; text && *text && n + 1 < opxy::draw::text_capacity; ++text) out[n++] = *text;
    out[n] = 0;
    return n;
}
inline u32 put_number(char* out, u32 n, u32 value) {
    char t[12];
    u32 k = 0;
    do { t[k++] = static_cast<char>('0' + value % 10); value /= 10; } while (value && k < 11);
    while (k && n + 1 < opxy::draw::text_capacity) out[n++] = t[--k];
    out[n] = 0;
    return n;
}
// "2/4": the bar within the loop (1-based) over its length in bars.
inline void bar_of(char* out, u32 at, u32 length, u32 bars) {
    u32 bar = length && bars ? at * bars / length + 1 : 1;
    if (bar > bars) bar = bars;
    u32 n = put_number(out, 0, bar);
    n = put(out, n, "/");
    put_number(out, n, bars);
}
inline Kind kind_of(u32 word) {
    const u32 state = word & 3u, mode = (word >> 2) & 3u;
    if (state == m::kEmpty) return kEmpty;
    if (state == m::kArmed) return kArmed;
    if (state == m::kRec) return kRec;
    if (mode == m::kPlay) return kPlay;
    if (mode == m::kDub) return kDub;
    return (word & 16u) ? kStop : kMuted;  // stopped by the transport, or muted by a double press
}
inline const char* label_of(Kind k) {
    static const char* const names[] = {"empty", "armed", "rec", "play", "dub", "stop", "muted"};
    return names[k];
}
inline const char* short_of(Kind k) {  // the header's State value, as the mockup
    static const char* const names[] = {"-", "arm", "rec", "play", "dub", "stop", "mute"};
    return names[k];
}
// Advance widths of the 13 px label font, in 1/1000 em (UniversNextPro-Light, approximate):
// stock has no text-anchor for machine text, so labels are centred from these.
inline u32 advance(char c) {
    if (c >= '0' && c <= '9') return 556;
    switch (c) {
    case ' ': return 278; case '/': return 278; case '-': return 333;
    case 'a': return 500; case 'b': return 556; case 'd': return 556; case 'e': return 500;
    case 'i': return 222; case 'l': return 222; case 'm': return 833; case 'n': return 556;
    case 'o': return 556; case 'p': return 556; case 'r': return 333; case 's': return 444;
    case 't': return 333; case 'u': return 556; case 'x': return 500; case 'y': return 500;
    default: return 556;
    }
}
// Q10 x of a 13 px label centred on cx (pixels).
inline i32 centred(i32 cx, const char* text) {
    u32 w = 0;
    for (; *text; ++text) w += advance(*text);
    // w/1000 em * 13 px, in Q10, halved.
    const i32 half_q10 = static_cast<i32>(w * 13u * 1024u / 2000u);
    return cx * opxy::draw::unit - half_q10;
}
// Q10 position at radius r (pixels) and angle (tenths of a degree, clockwise from 12).
inline i32 at_x(i32 r, i32 tenths) { return r * opxy::draw::sine(tenths); }
inline i32 at_y(i32 r, i32 tenths) { return -r * opxy::draw::sine(tenths + 900); }
// A layer that fills clockwise from 12 o'clock to `angle` (tenths) with two half rings
// and a black mask (all authored, filled): below half a turn, half A ends at the angle
// and the mask, over the left half, hides the part of A turned past 12; from half a
// turn, A covers the right half and B ends at the angle. Only one node turns per frame.
template <class F>
inline void fill_to(F& frame, u32 a, u32 b, u32 mask, i32 X, i32 Y, i32 angle) {
    using namespace opxy::draw;
    if (angle < 1800) {
        place(frame, a, X, Y, unit, 0, opxy::draw::Paint::keep);
        turn(frame, a, rotation(angle - 1800));
        place(frame, mask, X, Y, unit, 0, opxy::draw::Paint::keep);
    } else {
        place(frame, a, X, Y, unit, 0, opxy::draw::Paint::keep);
        place(frame, b, X, Y, unit, 0, opxy::draw::Paint::keep);
        turn(frame, b, rotation(angle - 1800));
    }
}
// Whole degrees (as tenths) of at/length around the ring, 0..359.
inline i32 degrees_of(u32 at, u32 length) {
    if (!length) return 0;
    // at < length; a take or loop under 11.9 M frames (4.5 minutes) keeps at * 360 in 32 bits.
    if (at >= length) return 3590;
    u32 d = length > 11000000u ? at / (length / 360u + 1u) : at * 360u / length;
    return static_cast<i32>(d >= 360 ? 359 : d) * 10;
}
}  // namespace detail

inline void display_reset(DisplayState& state) {
    for (opxy::u32 i = 0; i < opxy::looper_mirror::snapshot_words; ++i) state.words[i] = 0;
    state.seen = state.last = state.still_q10 = state.frames = state.bar = state.since_bar_q10 = 0;
    state.arrivals = state.gui_last = state.gui_still_q10 = state.source = 0;
}

inline void display(DisplayState& state, const opxy::SynthScreenInput& input, Frame& frame) {
    using namespace opxy::draw;
    using namespace detail;
    ++state.frames;
    const u32 elapsed = static_cast<u32>(clamp(input.elapsed(), 0, 1024));
    if (input.audio.words.size() == m::snapshot_words) {
        bool changed = !state.seen;
        for (u32 i = 0; i < m::snapshot_words; ++i) {
            if (state.words[i] != input.audio.words[i]) changed = true;
            state.words[i] = input.audio.words[i];
        }
        if (changed) ++state.arrivals;
        state.seen = 1;
    }
    // Word 0 counts the looper's audio blocks: still for 1.5 s means Aux 5 is not processing.
    if (state.words[0] != state.last) { state.last = state.words[0]; state.still_q10 = 0; }
    else if (state.still_q10 < 60u * 1024u) state.still_q10 += elapsed;
    const bool fast = state.seen && state.words[0] && state.still_q10 < 1536u;
    // The card route's word 0 moves on every looper GUI tick while its file is fresh.
    const volatile u32* g = m::gui();
    const u32 g0 = g ? g[0] : 0;
    if (g0 != state.gui_last) { state.gui_last = g0; state.gui_still_q10 = 0; }
    else if (state.gui_still_q10 < 60u * 1024u) state.gui_still_q10 += elapsed;
    const bool card = !fast && g0 && state.gui_still_q10 < 1536u;
    const bool live = fast || card;
    state.source = fast ? 1u : card ? 2u : 0u;
    u32 w[m::words];
    for (u32 i = 0; i < m::words; ++i) w[i] = card ? g[i] : state.words[i];
    // 004g: what this frame draws, for the looper's engine-page popups.
    if (volatile u32* s = m::screen()) {
        for (u32 i = 0; i < m::words; ++i) s[2 + i] = w[i];
        s[1] = live ? 1u : 0u;
        ++s[0];
    }
    const u32 head = w[1];
    const bool playing = live && (head & 1u) != 0;
    const u32 selected = (head >> 1) & 3u, bpm = (head >> 4) & 4095u, bar = head >> 16;
    // The beat, for the armed outline's blink: the bar counter moves on each downbeat.
    if (bar != state.bar) { state.bar = bar; state.since_bar_q10 = 0; }
    else if (state.since_bar_q10 < 60u * 1024u) state.since_bar_q10 += elapsed;
    const u32 beats_q10 = state.since_bar_q10 * bpm / 600u;
    const bool blink_on = !playing || (beats_q10 & 1023u) < 512u;

    char sel_state[header_capacity] = {}, sel_bar[header_capacity] = {};
    for (u32 r = 0; r < 4; ++r) {
        const i32 cx = L::ring_x0 + L::ring_dx * static_cast<i32>(r), cy = L::ring_y;
        const i32 X = cx * unit, Y = cy * unit;
        const u32 word = w[2 + 3 * r], at = w[3 + 3 * r], length = w[4 + 3 * r];
        const Kind kind = kind_of(word);
        const bool unloaded = kind == kEmpty && (word & m::kUnloaded);
        const u32 loop_bars = (word >> 8) & 31u, armed_bars = (word >> 16) & 31u, next_bars = (word >> 24) & 31u;
        const bool waiting = (word & 32u) != 0;
        // 004h: reversed (the play symbol points back), and 1/2 bar loops and takes.
        const bool reverse = (word & m::kReverse) != 0, half = (word & m::kHalf) != 0, next_half = (word & m::kNextHalf) != 0;
        const u32 first = L::first_ring + L::per_ring * r;
        for (u32 k = 0; k < L::per_ring; ++k) hide(frame, first + k);
        const i32 angle = kind == kStop ? 0 : degrees_of(at, length);
        // The band: full (play, stop, overdub), or filling to the take's end (rec); an
        // overdub's written part, thicker, fills under the full band up to the playhead.
        if (kind == kDub) fill_to(frame, first + L::thick_a, first + L::thick_b, first + L::mask, X, Y, angle);
        if (kind == kPlay || kind == kStop || kind == kDub)
            for (u32 k = 0; k < L::band_arcs; ++k) place(frame, first + L::band + k, X, Y, unit, 0, opxy::draw::Paint::keep);
        if (kind == kRec) fill_to(frame, first + L::band_a, first + L::band_b, first + L::mask, X, Y, angle);
        // The outline.
        if (kind == kEmpty)
            for (u32 k = 0; k < L::empty_dashes; ++k) place(frame, first + L::empty_dash + k, X, Y, unit, 0, opxy::draw::Paint::keep);
        if (kind == kArmed && blink_on)
            for (u32 k = 0; k < L::armed_dashes; ++k) place(frame, first + L::armed_dash + k, X, Y, unit, 0, opxy::draw::Paint::keep);
        if (kind == kMuted)
            for (u32 k = 0; k < L::muted_dashes; ++k) place(frame, first + L::muted_dash + k, X, Y, unit, 0, opxy::draw::Paint::keep);
        if (kind == kRec)
            for (u32 k = 0; k < L::thin_arcs; ++k) place(frame, first + L::thin + k, X, Y, unit, 0, opxy::draw::Paint::keep);
        // Bar ticks outside the ring, one per bar of the loop (or of the take).
        if (kind != kEmpty) {
            u32 n = kind == kArmed || kind == kRec ? armed_bars : loop_bars;
            if (n > L::ticks) n = L::ticks;
            for (u32 k = 0; k < n; ++k) {
                place(frame, first + L::tick + k, X, Y, unit, 0, opxy::draw::Paint::keep);
                turn(frame, first + L::tick + k, rotation(static_cast<i32>(3600u * k / n)));
            }
        }
        // The symbol in the middle.
        switch (kind) {
        case kArmed: place(frame, first + L::armed_ring, X, Y, unit, 0, opxy::draw::Paint::keep); break;
        case kRec: place(frame, first + L::dot, X, Y, unit, 0, opxy::draw::Paint::keep); break;
        case kPlay: place(frame, first + L::triangle, reverse ? X - unit : X + unit, Y, unit, 0, opxy::draw::Paint::keep); break;
        case kStop: place(frame, first + L::square, X, Y, unit, 0, opxy::draw::Paint::keep); break;
        case kDub:
            place(frame, first + L::dot, reverse ? X + 9 * unit : X - 9 * unit, Y, unit * 7 / 11, 0, opxy::draw::Paint::keep);
            place(frame, first + L::triangle, reverse ? X - 11 * unit : X + 11 * unit, Y, unit * 7 / 10, 0, opxy::draw::Paint::keep);
            break;
        case kMuted: place(frame, first + L::cross, X, Y, unit, 0, opxy::draw::Paint::keep); break;
        default: break;
        }
        if (kind == kPlay || kind == kDub) turn(frame, first + L::triangle, rotation(reverse ? 1800 : 0));
        // The playhead: a dot with a black halo, hollow when muted.
        if (kind == kRec || kind == kPlay || kind == kDub || kind == kStop || kind == kMuted) {
            const i32 radius = kind == kMuted ? 40 : 39;
            const i32 hx = X + at_x(radius, angle), hy = Y + at_y(radius, angle);
            place(frame, first + L::halo, hx, hy, unit, 0, opxy::draw::Paint::keep);
            place(frame, first + L::head, hx, hy, unit, kind == kMuted ? 1u : 0u, opxy::draw::Paint::fill_and_stroke);
        }
        // Labels: "1 play" and "2/4" (or "next 2") under the ring.
        char label[text_capacity], bar_text[text_capacity];
        u32 n = put_number(label, 0, r + 1);
        n = put(label, n, " ");
        n = put(label, n, unloaded ? "saved" : kind == kPlay && reverse ? "rev" : label_of(kind));
        if (waiting && (kind == kArmed || kind == kRec)) put(label, n, " mem");
        bar_text[0] = 0;
        if (unloaded) put(bar_text, 0, "no RAM");
        else if (kind == kEmpty) {
            n = put(bar_text, 0, "next ");
            if (next_half) put(bar_text, n, "1/2");
            else if (next_bars) put_number(bar_text, n, next_bars); else put(bar_text, n, "-");
        } else if (half) put(bar_text, 0, "1/2 bar");
        else if (kind == kArmed) { n = put(bar_text, 0, "0/"); put_number(bar_text, n, armed_bars); }
        else if (kind == kRec) bar_of(bar_text, at, length, armed_bars);
        else if (kind == kStop) { n = put(bar_text, 0, "1/"); put_number(bar_text, n, loop_bars); }
        else bar_of(bar_text, at, length, loop_bars);
        text(frame, 2 * r, centred(cx, label), 179 * unit, unit, label);
        text(frame, 2 * r + 1, centred(cx, bar_text), 196 * unit, unit, bar_text);
        if (r == selected) {
            copy(sel_state, header_capacity, unloaded ? "saved" : short_of(kind));
            copy(sel_bar, header_capacity, kind == kEmpty && !unloaded ? "-" : bar_text);
        }
    }
    // The selected loop's marker under its labels.
    if (live) place(frame, L::marker, (L::ring_x0 + L::ring_dx * static_cast<i32>(selected)) * unit, 205 * unit, unit, 0, opxy::draw::Paint::keep);
    else hide(frame, L::marker);
    // 004g: the 004d diagnostics (data, stage, looper, card, link) are hidden now
    // both links are proven; only "no link" shows, when neither route brings state.
    text(frame, L::link_text, 6 * unit, 36 * unit, unit, "");
    text(frame, L::diag_text, 6 * unit, 52 * unit, unit, "");
    text(frame, L::source_text, 380 * unit, 36 * unit, unit, fast || card ? "" : "no link");

    // The header shows the selected loop, its state, its bar and the sequencer.
    char sel_name[header_capacity] = {};
    if (live) { sel_name[0] = 'L'; sel_name[1] = static_cast<char>('1' + selected); sel_name[2] = 0; }
    header(frame, 0, live ? sel_name : "-");
    header(frame, 1, live ? sel_state : "-");
    header(frame, 2, live ? sel_bar : "-");
    header(frame, 3, !live ? "-" : playing ? "play" : "stop");
}
}
