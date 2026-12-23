// The Looper screen's checks (test 004c, Four Rings as 004b), compiled for the host and run by
// python sdk.py test --machine <folder>: silent voices, a track stage that copies the
// looper's mirror into its words (unchanged from 004a), and the Four Rings display for
// every looper state: which nodes show, where, how they are painted, the labels and the
// header, and how many nodes
// change per frame.
#include "../engine.cpp"
#include "../display.cpp"
#include "scenarios.h"
#include <opxy/testing/HostTelemetryBank.hpp>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
namespace m = opxy::looper_mirror;
namespace L = loopview::layout;
using opxy::draw::unit;
int failures = 0, checks = 0;
void check(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", what); }
}
loopview::DisplayState state;
loopview::Frame frame, previous;
opxy::draw::AudioInput input;
void draw_screen() {
    const opxy::SynthScreenInput screen{input, false, opxy::ScreenAudio::read<1>(input), {}, {}};
    loopview::display(state, screen, frame);
}
void feed(const opxy::u32* w, opxy::i32 elapsed) {
    std::memset(&input, 0, sizeof input);
    input.elapsed = elapsed;
    input.audio_count = m::snapshot_words;
    for (unsigned i = 0; i < m::words; ++i) input.audio_words[i] = w[i];
    draw_screen();
}
// A scenario's words, shown after a bar change and then `beat` beats into the bar (150 BPM).
void show(opxy::u32* w, double beat) {
    loopview::display_reset(state);
    std::memset(&frame, 0, sizeof frame);
    feed(w, 17);
    w[0] += 1;
    feed(w, static_cast<opxy::i32>(beat * 0.4 * 1024));
}
const opxy::draw::Node& node(unsigned ring, unsigned part) { return frame.nodes[L::first_ring + L::per_ring * ring + part]; }
bool shown(const opxy::draw::Node& n) { return n.x != opxy::draw::hidden_x * unit || n.y != opxy::draw::hidden_y * unit; }
unsigned count(unsigned ring, unsigned part, unsigned n) {
    unsigned c = 0;
    for (unsigned k = 0; k < n; ++k) c += shown(node(ring, part + k));
    return c;
}
bool at(const opxy::draw::Node& n, int x, int y) { return n.x == x * unit && n.y == y * unit; }
bool text_is(unsigned slot, const char* s) { return !std::strcmp(frame.texts[slot].chars, s); }
bool head_at(unsigned ring, double degrees, int radius) {
    const opxy::draw::Node& h = node(ring, L::head);
    const double cx = 60 + 120 * ring, cy = 106, a = degrees * 3.14159265358979 / 180;
    return std::fabs(h.x / 1024.0 - (cx + radius * std::sin(a))) < 0.6 && std::fabs(h.y / 1024.0 - (cy - radius * std::cos(a))) < 0.6;
}
unsigned visible_parts(unsigned ring) {
    unsigned c = 0;
    for (unsigned k = 0; k < L::per_ring; ++k) c += shown(node(ring, k));
    return c;
}
bool turned(const opxy::draw::Node& n, int tenths) {
    const opxy::draw::Turn t = opxy::draw::rotation(tenths);
    return n.cos == t.cos && n.sin == t.sin && n.x != opxy::draw::hidden_x * unit;
}
unsigned changed() {
    unsigned c = 0;
    for (unsigned i = 0; i < L::nodes; ++i) c += std::memcmp(&frame.nodes[i], &previous.nodes[i], sizeof frame.nodes[i]) != 0;
    // 004d: the two grey diagnostic lines count on purpose (every frame a snapshot moves);
    // they are left out here, so the budget measures the drawing as before.
    for (unsigned i = 0; i < L::texts; ++i)
        if (i != L::link_text && i != L::diag_text)
            c += std::memcmp(&frame.texts[i], &previous.texts[i], sizeof frame.texts[i]) != 0;
    return c;
}
}

int main() {
    bool ok = true;
    static loopview::Voice voice;
    static loopview::Shared shared;
    const opxy::i32 parameters[8] = {0, 0, 0, 0};
    opxy::u32 pitch[opxy::block_frames];
    for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = 42852281u;
    opxy::i32 output[opxy::block_frames];
    opxy::u32 words[m::snapshot_words] = {};
    const opxy::AudioContext context(0, words, m::snapshot_words);
    loopview::initialize(voice, shared, 1);
    loopview::start(voice, shared, 1);
    for (unsigned b = 0; b < 690; ++b) {
        loopview::render(voice, shared, 1, output, parameters, pitch, context);
        for (unsigned i = 0; i < opxy::block_frames; ++i) ok = ok && output[i] == 0;
    }
    check(ok, "voices are silent");
    // The track stage copies the mirror (as in 004a).
    volatile opxy::u32* mirror = m::mirror();
    opxy::u32 w[m::words];
    scenarios::mockup(w, 3.6, 7);
    for (unsigned i = 0; i < m::words; ++i) mirror[i] = w[i];
    static loopview::TrackState track;
    opxy::i32 sum[128] = {};
    loopview::track_reset(track, shared, 0);
    loopview::track_process(track, shared, 0, sum, parameters, 0, context);
    ok = true;
    for (unsigned i = 0; i < m::words; ++i) ok = ok && words[i] == w[i];
    for (unsigned i = 0; i < 128; ++i) ok = ok && sum[i] == 0;
    check(ok, "track stage copies the mirror and stays silent");
    check(words[14] == 1 && words[15] == m::kStageMark, "004d: the stage counts its block and marks the snapshot");
    loopview::track_process(track, shared, 0, sum, parameters, 0, context);
    check(words[14] == 2, "004d: the stage count moves every block");

    loopview::display_reset(state);
    for (unsigned n = 0; n < m::snapshot_words; ++n) {
        input.audio_count = n;
        input.audio_words[0] = 99;
        draw_screen();
        check(!state.seen && !state.arrivals, "ignore incomplete audio snapshots");
    }

    // 1 armed (mockup frame 1, t = 0.55 bars, on the beat): L1 armed for 2 bars.
    scenarios::mockup(w, 0.55, 10);
    show(w, 0.2);
    check(opxy::draw::valid(frame), "armed: valid frame");
    check(count(0, L::armed_dash, L::armed_dashes) == 12 && shown(node(0, L::armed_ring)) && at(node(0, L::armed_ring), 60, 106),
          "armed: dashed outline and hollow centre");
    check(count(0, L::tick, L::ticks) == 2 && node(0, L::tick + 1).cos == -1024 && node(0, L::tick + 1).sin == 0,
          "armed: two bar ticks, the second at 6 o'clock");
    check(!shown(node(0, L::band)) && !shown(node(0, L::band_a)) && !shown(node(0, L::head)) && visible_parts(0) == 15,
          "armed: no band, no playhead");
    check(text_is(0, "1 armed") && text_is(1, "0/2"), "armed: labels");
    check(!std::strcmp(frame.header[0], "L1") && !std::strcmp(frame.header[1], "arm") && !std::strcmp(frame.header[2], "0/2") &&
          !std::strcmp(frame.header[3], "play"), "armed: header");
    check(at(frame.nodes[L::marker], 60, 205) && text_is(L::source_text, "") && state.source == 1, "armed: marker under L1, link ok (004g: no readout)");
    // L2 plays bar 2 of 4, L3 is muted at 6/8, L4 is empty.
    check(shown(node(1, L::band)) && shown(node(1, L::band + 1)) && !shown(node(1, L::mask)) && shown(node(1, L::triangle)) && at(node(1, L::triangle), 181, 106),
          "play: band and triangle");
    check(count(1, L::tick, L::ticks) == 4 && head_at(1, 166, 39) && node(1, L::head).shade == 0 &&
          node(1, L::head).paint == opxy::draw::Paint::fill_and_stroke && shown(node(1, L::halo)), "play: ticks and playhead");
    check(text_is(2, "2 play") && text_is(3, "2/4"), "play: labels");
    check(count(2, L::muted_dash, L::muted_dashes) == 8 && shown(node(2, L::cross)) && !shown(node(2, L::band)) &&
          node(2, L::head).shade == 1 && head_at(2, 249, 40) && count(2, L::tick, L::ticks) == 8, "muted: dashed, X, hollow playhead");
    check(text_is(4, "3 muted") && text_is(5, "6/8"), "muted: labels");
    check(count(3, L::empty_dash, L::empty_dashes) == 24 && visible_parts(3) == 24, "empty: dotted ring only");
    check(text_is(6, "4 empty") && text_is(7, "next 2"), "empty: labels");
    w[11] |= m::kUnloaded;
    show(w, 0);
    check(text_is(6, "4 saved") && text_is(7, "no RAM"), "a saved loop without memory is not empty");
    w[11] &= ~m::kUnloaded;
    // Off the beat the armed outline blinks off; the centre stays.
    show(w, 0.6);
    check(count(0, L::armed_dash, L::armed_dashes) == 0 && shown(node(0, L::armed_ring)), "armed: blinks off the beat");
    show(w, 1.2);
    check(count(0, L::armed_dash, L::armed_dashes) == 12, "armed: back on the next beat");

    // 2 recording (t = 1.7): L1 has recorded 35% of 2 bars.
    scenarios::mockup(w, 1.7, 20);
    show(w, 0.8);
    check(opxy::draw::valid(frame), "rec: valid frame");
    check(shown(node(0, L::thin)) && shown(node(0, L::band_a)) && shown(node(0, L::mask)) && !shown(node(0, L::band_b)) &&
          !shown(node(0, L::band)) && turned(node(0, L::band_a), 1260 - 1800) && shown(node(0, L::dot)) && node(0, L::dot).scale == unit,
          "rec: thin ring, half band turned to end at 126 degrees under its mask, dot");
    check(head_at(0, 126, 39) && count(0, L::tick, L::ticks) == 2 && text_is(0, "1 rec") && text_is(1, "1/2"), "rec: playhead, ticks, labels");
    check(!std::strcmp(frame.header[1], "rec") && !std::strcmp(frame.header[2], "1/2"), "rec: header");
    // Past half a turn: half A covers the right, half B ends at the angle, no mask.
    scenarios::mockup(w, 2.6, 25);
    show(w, 0.8);
    check(shown(node(0, L::band_a)) && turned(node(0, L::band_a), 0) && shown(node(0, L::band_b)) &&
          turned(node(0, L::band_b), 2880 - 1800) && !shown(node(0, L::mask)) && text_is(1, "2/2"), "rec: past half a turn");

    // 3 playing (t = 3.6): L1 plays bar 1 of 2.
    scenarios::mockup(w, 3.6, 30);
    show(w, 0.4);
    check(shown(node(0, L::band)) && !shown(node(0, L::thick_a)) && shown(node(0, L::triangle)) && !shown(node(0, L::thin)) && !shown(node(0, L::dot)) &&
          head_at(0, 108, 39) && text_is(0, "1 play") && text_is(1, "1/2"), "play: L1");
    check(!std::strcmp(frame.header[1], "play") && !std::strcmp(frame.header[2], "1/2"), "play: header");

    // 4 overdub (t = 5.75): the written part is thicker, up to the playhead at 135 degrees.
    scenarios::mockup(w, 5.75, 40);
    show(w, 0.4);
    check(shown(node(0, L::band)) && shown(node(0, L::thick_a)) && turned(node(0, L::thick_a), 1350 - 1800) &&
          shown(node(0, L::mask)) && !shown(node(0, L::thick_b)) && shown(node(0, L::dot)) && node(0, L::dot).scale == unit * 7 / 11 &&
          at(node(0, L::dot), 51, 106) && node(0, L::triangle).scale == unit * 7 / 10 && at(node(0, L::triangle), 71, 106),
          "dub: thick band to the playhead, dot and small triangle");
    check(text_is(0, "1 dub") && !std::strcmp(frame.header[1], "dub") && head_at(0, 135, 39), "dub: labels and header");

    // Stopped by the transport: L1 and L2 stop (square, playhead at the top), L3 stays muted.
    {
        scenarios::Loop loops[4] = {{"stop", 2, 0.4, 1, false}, {"stop", 4, 0.7, 1, false}, {"muted", 8, 0.3, 1, false}, {"empty", 1, 0, 0, false}};
        scenarios::words_for(w, loops, false, 1, 50, 50);
        show(w, 0);
        check(shown(node(0, L::square)) && shown(node(0, L::band)) && head_at(0, 0, 39) && text_is(0, "1 stop") && text_is(1, "1/2"),
              "stop: square, full band, playhead at the top");
        check(!std::strcmp(frame.header[0], "L2") && !std::strcmp(frame.header[1], "stop") && !std::strcmp(frame.header[3], "stop") &&
              at(frame.nodes[L::marker], 180, 205) && text_is(7, "next 1"), "stop: header and marker on L2");
        // At rest: the block counter moves, nothing else does, nothing is redrawn.
        unsigned most = 0;
        for (unsigned f = 0; f < 120; ++f) {
            previous = frame;
            w[0] += 3;
            feed(w, 17);
            const unsigned c = changed();
            if (c > most) most = c;
        }
        check(most == 0, "at rest: no node changes");
        if (most) std::printf("  at rest: %u changes\n", most);
    }

    // Recording just started (3 degrees): a sliver of band; waiting for memory says so.
    {
        scenarios::Loop loops[4] = {{"rec", 1, 0.01, 0.01, true}, {"armed", 16, 0, 0, true}, {"empty", 4, 0, 0, false}, {"empty", 8, 0, 0, false}};
        scenarios::words_for(w, loops, true, 0, 60, 60);
        show(w, 0);
        check(turned(node(0, L::band_a), 30 - 1800) && shown(node(0, L::mask)) && shown(node(0, L::thin)) && text_is(0, "1 rec mem") && text_is(1, "1/1") &&
              count(0, L::tick, L::ticks) == 1, "rec start: a sliver of band");
        check(text_is(2, "2 armed mem") && count(1, L::tick, L::ticks) == 16 && text_is(3, "0/16"), "armed 16 bars: 16 ticks");
        check(opxy::draw::valid(frame), "rec start: valid frame");
    }
    // An overdub nearly round: the thick halves cover the whole ring.
    {
        scenarios::Loop loops[4] = {{"dub", 4, 0.998, 1, false}, {"empty", 2, 0, 0, false}, {"empty", 2, 0, 0, false}, {"empty", 2, 0, 0, false}};
        scenarios::words_for(w, loops, true, 0, 70, 70);
        show(w, 0);
        check(turned(node(0, L::thick_a), 0) && turned(node(0, L::thick_b), 3590 - 1800) && !shown(node(0, L::mask)) &&
              text_is(1, "4/4"), "dub at 359 degrees: fully thick");
    }
    // No link: nothing arrived yet.
    {
        loopview::display_reset(state);
        std::memset(&frame, 0, sizeof frame);
        std::memset(&input, 0, sizeof input);
        input.elapsed = 17;
        draw_screen();
        check(text_is(L::source_text, "no link") && text_is(L::link_text, "") &&
              text_is(L::diag_text, "") && !std::strcmp(frame.header[0], "-") && !std::strcmp(frame.header[3], "-") &&
              !shown(frame.nodes[L::marker]) && text_is(0, "1 empty") && text_is(1, "next -") && count(0, L::empty_dash, L::empty_dashes) == 24,
              "no link: empty rings, dashes in the header, indicator on");
        check(opxy::draw::valid(frame), "no link: valid frame");
    }
    // A stale link: the looper stopped processing for 1.5 s; the last state stays, flagged.
    {
        scenarios::mockup(w, 3.6, 80);
        show(w, 0);
        check(text_is(L::source_text, "") && state.source == 1, "live: indicator off");
        input.audio_count = 0;
        input.elapsed = 1024;
        draw_screen();
        draw_screen();
        check(text_is(L::source_text, "no link") && !std::strcmp(frame.header[0], "-") && text_is(0, "1 play"), "stale: indicator on, last state kept");
    }
    // 004d: the diagnostic lines and the card route.
    {
        volatile opxy::u32* g = m::gui();
        for (unsigned i = 0; i < m::gui_words; ++i) g[i] = 0;
        loopview::display_reset(state);
        std::memset(&frame, 0, sizeof frame);
        // Snapshots from a stage that runs but sees no looper (all mirror words zero).
        opxy::u32 z[m::snapshot_words] = {};
        z[14] = 321; z[15] = m::kStageMark;
        std::memset(&input, 0, sizeof input);
        input.audio_count = m::snapshot_words; input.elapsed = 17;
        for (unsigned i = 0; i < m::snapshot_words; ++i) input.audio_words[i] = z[i];
        draw_screen();
        z[14] = 322;
        for (unsigned i = 0; i < m::snapshot_words; ++i) input.audio_words[i] = z[i];
        draw_screen();
        check(state.arrivals == 2 && state.words[14] == 322 && state.words[0] == 0 && text_is(L::link_text, "") &&
              text_is(L::diag_text, "") && text_is(L::source_text, "no link"), "004d: stage runs, no looper: data and stage move, looper 0 (004g: hidden)");
        // A snapshot without the stage's mark: stage shows "?".
        z[15] = 0;
        for (unsigned i = 0; i < m::snapshot_words; ++i) input.audio_words[i] = z[i];
        draw_screen();
        check(state.arrivals == 3 && state.words[15] != m::kStageMark && text_is(L::link_text, ""), "004d: unmarked snapshot (004g: hidden)");
        // Nothing from the audio side, the card route moving: rings drawn from gui().
        loopview::display_reset(state);
        std::memset(&frame, 0, sizeof frame);
        std::memset(&input, 0, sizeof input);
        input.elapsed = 17;
        opxy::u32 c[m::words];
        scenarios::mockup(c, 3.6, 90);
        for (unsigned i = 0; i < m::words; ++i) g[i] = c[i];
        g[14] = 5;
        draw_screen();
        g[0] = g[0] + 1;
        draw_screen();
        check(state.source == 2 && text_is(L::source_text, "") && !std::strcmp(frame.header[0], "L1") && text_is(2, "2 play") &&
              text_is(L::diag_text, "") && text_is(L::link_text, ""),
              "004d: card route draws the rings when no snapshot comes");
        check(opxy::draw::valid(frame), "004d: card route: valid frame");
        // The card route goes quiet for 1.5 s: no link.
        input.elapsed = 1024;
        draw_screen();
        draw_screen();
        check(text_is(L::source_text, "no link") && !std::strcmp(frame.header[0], "-"), "004d: card route stale: no link");
        // A live snapshot wins over the card route.
        scenarios::mockup(w, 0.55, 10);
        g[0] = g[0] + 1;
        show(w, 0.2);
        check(state.source == 1 && text_is(L::source_text, "") && text_is(0, "1 armed"), "004d: fast link wins over the card route");
        for (unsigned i = 0; i < m::gui_words; ++i) g[i] = 0;
    }

    // 004g: every frame drawn counts the screen's heartbeat (the looper's engine-page controls).
    {
        const opxy::u32 before = m::screen()[0];
        scenarios::mockup(w, 3.6, 80);
        show(w, 0);
        show(w, 0);
        bool same = true;
        for (unsigned i = 0; i < m::words; ++i) same = same && m::screen()[2 + i] == w[i];
        check(m::screen()[0] == before + 4 && m::screen()[1] == 1 && same, "004g: each frame moves the screen heartbeat and copies what it draws");
    }

    // 004h: a reversed loop's play symbol points back ("1 rev"), an overdub's swaps
    // sides; a 1/2 bar loop says "1/2 bar", an empty loop's next take "next 1/2".
    {
        const scenarios::Loop loops[4] = {{"play", 1, 0.25, 1, false}, {"dub", 2, 0.5, 1, false}, {"empty", 1, 0, 0, false}, {"play", 1, 0.5, 1, false}};
        scenarios::words_for(w, loops, true, 0, 300, 9000);
        w[2] |= m::kReverse; w[5] |= m::kReverse; w[8] |= m::kNextHalf; w[11] |= m::kHalf;
        show(w, 1);
        check(opxy::draw::valid(frame), "004h: valid frame");
        check(turned(node(0, L::triangle), 1800) && at(node(0, L::triangle), 59, 106) && text_is(0, "1 rev"),
              "004h: reversed: the play symbol points back (and sits a pixel left), label \"1 rev\"");
        check(turned(node(1, L::triangle), 1800) && at(node(1, L::triangle), 169, 106) && at(node(1, L::dot), 189, 106) && text_is(2, "2 dub"),
              "004h: reversed overdub: the dot right, the symbol left pointing back");
        check(text_is(5, "next 1/2"), "004h: an empty loop's next take at 1/2 bar: \"next 1/2\"");
        check(text_is(6, "4 play") && text_is(7, "1/2 bar") && turned(node(3, L::triangle), 0) && at(node(3, L::triangle), 421, 106),
              "004h: a 1/2 bar loop: \"1/2 bar\", forward symbol as before");
        w[2] &= ~m::kReverse; w[5] &= ~m::kReverse;
        w[0] += 1;
        feed(w, 17);
        check(turned(node(0, L::triangle), 0) && at(node(0, L::triangle), 61, 106) && text_is(0, "1 play") &&
              turned(node(1, L::triangle), 0) && at(node(1, L::triangle), 191, 106) && at(node(1, L::dot), 171, 106),
              "004h: forward again: as 004g draws it");
    }

    // Change budget at 60 frames a second over the mockup's whole story (11 bars):
    // steady frames stay at or under 20 changed nodes, texts or paths.
    {
        scenarios::mockup(w, 0, 100);
        show(w, 0);
        unsigned steady = 0, transition = 0, total = 0, frames = 0;
        opxy::u32 last_kinds = 0;
        for (double t = 0; t < 11; t += 1.0 / (60 * 1.6)) {
            previous = frame;
            scenarios::mockup(w, t, w[0] + 6);
            const opxy::u32 kinds = w[2] & 15u;
            feed(w, 17);
            const unsigned c = changed();
            total += c; ++frames;
            if (kinds != last_kinds) { if (c > transition) transition = c; }
            else if (c > steady) steady = c;
            last_kinds = kinds;
            if (!opxy::draw::valid(frame)) { check(false, "story: valid frame"); break; }
        }
        std::printf("  story: %u frames, most changed %u steady, %u on a state change, %.1f on average\n", frames, steady,
                    transition, static_cast<double>(total) / frames);
        check(steady <= 20, "story: at most 20 changes on a steady frame");
        check(transition <= 40, "story: a state change stays under 40 changes");
    }

    // 004c: garbage in, a valid frame out. Random mirror words (any 32 bits, as a torn
    // or foreign snapshot would give), random elapsed times and missing snapshots: every
    // frame stays valid, every text and header ends inside its slot, and every node is
    // either parked or on the screen.
    {
        loopview::display_reset(state);
        std::memset(&frame, 0, sizeof frame);
        opxy::u32 seed = 12345u;
        auto next = [&]() { seed = seed * 1664525u + 1013904223u; return seed; };
        bool valid = true, ended = true, placed = true;
        for (unsigned k = 0; k < 200000 && valid && ended && placed; ++k) {
            opxy::u32 r[m::snapshot_words];
            for (unsigned i = 0; i < m::snapshot_words; ++i) {
                const opxy::u32 v = next();
                r[i] = (k & 3u) == 0 ? v : (k & 3u) == 1 ? v & 0x1f1f1f3fu : (k & 3u) == 2 ? ~0u : v % 5000000u;
            }
            std::memset(&input, 0, sizeof input);
            input.elapsed = static_cast<opxy::i32>(next() % 4000u) - 1000;
            input.audio_count = next() % 3u ? 1u + next() % m::snapshot_words : 0u;
            for (unsigned i = 0; i < m::snapshot_words; ++i) input.audio_words[i] = r[i];
            // 004d: the card route's words, random too (moving on some frames).
            if ((k & 7u) == 5u) for (unsigned i = 0; i < m::gui_words; ++i) m::gui()[i] = r[(i + k) % m::snapshot_words];
            draw_screen();
            valid = opxy::draw::valid(frame);
            for (unsigned i = 0; i < L::texts; ++i) ended = ended && std::memchr(frame.texts[i].chars, 0, sizeof frame.texts[i].chars);
            for (unsigned i = 0; i < 4; ++i) ended = ended && std::memchr(frame.header[i], 0, sizeof frame.header[i]);
            for (unsigned i = 0; i < L::nodes; ++i) {
                const opxy::draw::Node& n = frame.nodes[i];
                if (!shown(n)) continue;
                placed = placed && n.x >= -8 * unit && n.x <= 488 * unit && n.y >= -8 * unit && n.y <= 230 * unit;
            }
        }
        check(valid, "004c: random mirror words: every frame valid");
        check(ended, "004c: random mirror words: texts and headers end inside their slots");
        check(placed, "004c: random mirror words: every node parked or on the screen");
    }

    std::printf("looper screen: %d checks, %d failed\n", checks, failures);
    std::puts(failures ? "FAIL looper screen" : "looper screen: all passed");
    return failures ? 1 : 0;
}
