// Kit 056 used a spare bar index to distinguish side messages from control rows.
// Check the actual extension layout. A six-choice row must leave 15 payload bits.
namespace sideframes {
namespace X = opxy::extensions;
namespace msg = ::looper::messages;
using hard::Gui;
using controls::click;
using controls::step;

void coding() {
    const auto& rows = X::looper::input_controls;
    static_assert(msg::compatible(X::looper::input_controls));
    msg::Decoder decoder{};
    u32 choices[] = {3, 5, 9, 12, 3, 1, 0};
    decoder.read(rows, msg::pack_rows(rows, choices), {});
    bool all = true;
    for (u32 v = 0; v < msg::payload_limit && all; ++v) {
        const u32 packed = msg::pack_side(rows, v);
        // The Kit 056 marker for six choices with default index two is 6 XOR 2.
        const u32 expected = (v & 3u) | (4u << 2) | ((v >> 2) << 5);
        const auto back = decoder.read(rows, packed | msg::switches(true, v, v >> 3), {});
        all = packed == expected && back.side == (0x80000000u | v) && back.held &&
              back.presses == (v & 7u) && back.command == ((v >> 3) & 1u);
        for (u32 i = 0; i < 7; ++i) all = all && back.choices[i] == choices[i];
    }
    EXPECT(all, "every side payload preserves the selected rows and button state");
    bool none = true;
    for (u32 b = 0; b < 6; ++b)
        for (u32 slot = 0; slot < 4; ++slot) {
            choices[0] = slot;
            choices[1] = b;
            const auto decoded = decoder.read(rows, msg::pack_rows(rows, choices), {});
            none = none && !decoded.side && decoded.choices[0] == slot && decoded.choices[1] == b;
        }
    EXPECT(none, "no loop or bar choice decodes as a side frame");
    // 004g's rows (five bar choices, "2" first chosen) keep their old marker, all ones.
    static constexpr const char* bars5[] = {"1", "2", "4", "8", "16"};
    live_input::Controls old = rows;
    old.rows[1] = {"bars", bars5, 5, 1};
    EXPECT(msg::marker(old) == 7u, "004g uses the all-ones marker");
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

void press_during_clock() {
    const auto original = fake::sender;
    fake::sender = {};
    const auto& controls = X::looper::input_controls;
    msg::Decoder decoder{};
    u32 choices[] = {1, 2, 15, 15, 2, 0, 1};
    decoder.read(controls, controls.message(choices, 0), {});
    fake::sender.side(3);
    choices[0] = 3;
    fake::sender.button(true);
    const auto clock = decoder.read(controls, controls.message(choices, 0), {});
    EXPECT(clock.side && clock.choices[0] == 1 && !clock.presses && !clock.held,
           "the previous slot cannot receive a press during a clock message");
    fake::sender.button(false);
    fake::sender.tick(fake::sender.since + 10);
    fake::sender.tick(fake::sender.since + 20);
    EXPECT(!fake::sender.side(4), "a second clock message cannot displace a pending press");
    const auto row = decoder.read(controls, controls.message(choices, 0), {});
    EXPECT(!row.side && row.choices[0] == 3 && row.presses == 1 && !row.held,
           "a quick press reaches the newly selected slot with its rows");
    fake::sender = original;
}
void run() {
    coding();
    press_during_clock();
    play_is_seen();
    press_stopped_then_play();
    press_playing();
}
}
