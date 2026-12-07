// 001c: the GUI's frames to the audio side, coded by the SDK itself (live_input_transport.hpp).
// Release 001b (looper 004i on stock 1.2.1): the six bar choices left no row to mark a
// side frame, so the SDK refused every frame. The screen showed "seq stop" under Play,
// presses only showed their popup, and an armed loop sat at bar 0. These checks fail on
// the old coding and pass with the 001c marker.
namespace sideframes {
namespace X = opxy::extensions;
namespace lt = ::opxy::platform::live_input_transport;
using hard::Gui;
using controls::click;
using controls::step;

void coding() {
    const auto& rows = X::looper::input_controls;
    EXPECT(lt::side_capacity(rows) == 15, "001c: the looper's rows leave 15 payload bits for side frames");
    bool all = true;
    for (u32 v = 0; v < (1u << 15) && all; ++v) {
        u32 back = 0;
        all = lt::side_unpack(rows, lt::tag | lt::side_pack(rows, v), back) && back == v;
    }
    EXPECT(all, "001c: every 15 bit payload comes back as sent");
    // A real choices word is never read as a side frame.
    bool none = true;
    u32 choices[live_input::row_count] = {};
    for (u32 b = 0; b < 6 && none; ++b)
        for (u32 s = 0; s < 4 && none; ++s) {
            choices[0] = s; choices[1] = b; choices[2] = 15; choices[3] = 15; choices[4] = 2; choices[5] = 0; choices[6] = 1;
            u32 ignored;
            none = !lt::side_unpack(rows, lt::tag | lt::option_bits(rows, choices, 0), ignored);
        }
    EXPECT(none, "001c: no real choice of loop and bars reads as a side frame");
    // 004g's rows (five bar choices, "2" first chosen) keep their old marker, all ones.
    static constexpr const char* bars5[] = {"1", "2", "4", "8", "16"};
    live_input::Controls old = rows;
    old.rows[1] = {"bars", bars5, 5, 1};
    u32 shift = 0, bits = 0, mark = 0;
    EXPECT(lt::side_marker(old, shift, bits, mark) && shift == 8 && bits == 3 && mark == 7u,
           "001c: 004g's rows mark side frames exactly as before (bars field all ones)");
}

u32 m_bar() { return ::opxy::looper_mirror::mirror()[1] >> 16; }

// Play reaches the audio side and its bar counter moves (the screen's "seq" and "bar").
void play_is_seen() {
    Gui g;
    controls::start(g);   // plays
    const u32 bar0 = m_bar();
    step(g, 6000);
    EXPECT(X::looper::engine.playing(), "001c: Play on the GUI: the audio side plays (seq play)");
    EXPECT(m_bar() != bar0, "001c: ...and its bar counter moves");
}

// Stopped: a press arms the empty loop; Play then records it from the first bar, and
// two bars later it plays back with the input silent.
void press_stopped_then_play() {
    Gui g;
    hard::fresh();
    X::looper::engine_keys = X::looper::EngineKeys();
    X::looper::last_slot_command = 0;
    fake::engine_keys = controls::kPage;
    fake::rows[0] = fake::bank = 0;
    controls::beat = true;
    fake::popups.clear();
    g.p.choices[1] = 2;   // 2 bars
    step(g, 200);
    click(g, 0);
    EXPECT(g.slot(0).state() == Slot::kArmed, "001c: stopped, E1 pressed: loop 1 arms (not just the popup)");
    g.play();
    g.sound = true;
    bool rec = false, loop = false;
    for (u32 k = 0; k < 20000 && !loop; ++k) {
        step(g, 1);
        rec = rec || g.slot(0).state() == Slot::kRecording;
        loop = g.slot(0).state() == Slot::kLoop;
    }
    g.sound = false;
    EXPECT(rec, "001c: ...Play starts the take");
    EXPECT(loop && g.slot(0).length() == ::looper::bar_frames(2, 900), "001c: ...and after two bars it loops, exactly 2 bars");
    double peak = 0;
    for (u32 k = 0; k < 400; ++k) { step(g, 1); for (u32 i = 0; i < 128; ++i) peak = std::max(peak, std::fabs(static_cast<double>(g.buf[i]))); }
    EXPECT(peak > 0, "001c: ...and plays back with the input silent");
}

// Playing: a press arms; the take starts on the next bar line, then loops.
void press_playing() {
    Gui g;
    controls::start(g);
    step(g, 1500);
    click(g, 1);
    EXPECT(g.slot(1).state() == Slot::kArmed || g.slot(1).state() == Slot::kRecording, "001c: playing, E2 pressed: loop 2 arms");
    EXPECT(controls::record_with(g, 2), "001c: playing, E3 pressed: loop 3 records at the next bar and loops");
}

void run() {
    coding();
    play_is_seen();
    press_stopped_then_play();
    press_playing();
}
}
