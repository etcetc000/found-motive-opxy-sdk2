// 004g: the Looper screen's engine page. E1-E4 pressed are loops 1-4's own buttons
// (and select the loop), Shift + press mutes or unmutes, held 2 s clears a muted loop
// (or undoes/redoes), each with a short popup. Driven end to end like hard::Gui: the
// GUI tick polls the keys, a command frame reaches the audio side a block later.
namespace controls {
namespace X = opxy::extensions;
namespace m = opxy::looper_mirror;
using hard::Gui;
const u32 kPage = 0x80000000u, kShift = 16u;
bool beat = true;   // the Looper screen drawing
void step(Gui& g, u32 n) {
    for (u32 k = 0; k < n; ++k) {
        if (beat) {   // the Looper screen drawing, here from the audio side's own mirror
            volatile u32* s = m::screen();
            ++s[0];
            for (u32 i = 0; i < m::words; ++i) s[2 + i] = m::mirror()[i];
            s[1] = 1;
        }
        g.p.choices[0] = fake::rows[0];   // the SDK's live word carries the selected row
        g.block();
    }
}
void ms(Gui& g, u32 millis) { step(g, millis * 44100 / 64000 + 1); }
// A click of encoder e (0-3), held for millis.
void click(Gui& g, u32 e, u32 millis = 150, bool shift = false) {
    fake::engine_keys = kPage | 1u << e | (shift ? kShift : 0u);
    ms(g, millis);
    fake::engine_keys = kPage;
    ms(g, 60);
}
void start(Gui& g) {
    hard::fresh();
    X::looper::engine_keys = X::looper::EngineKeys();
    X::looper::last_slot_command = 0;
    fake::engine_keys = kPage;
    fake::rows[0] = fake::bank = 0;
    beat = true;
    fake::popups.clear();
    g.play();
    step(g, 200);
}
bool popped(const std::string& t) {
    for (auto& p : fake::popups) if (p == t) return true;
    if (std::getenv("SHOW_POPUPS")) { std::fprintf(stderr, "want [%s], have:", t.c_str()); for (auto& p : fake::popups) std::fprintf(stderr, " [%s]", p.c_str()); std::fprintf(stderr, "\n"); }
    return false;
}
// Records loop e from its encoder (2 bars), until it plays.
bool record_with(Gui& g, u32 e) {
    g.p.choices[1] = 2;
    click(g, e);
    g.sound = true;
    bool ok = false;
    for (u32 k = 0; k < 20000 && !ok; ++k) { step(g, 1); ok = g.slot(e).state() == Slot::kLoop; }
    g.sound = false;
    step(g, 200);
    return ok;
}
bool muted(const Gui& g, u32 e) { return g.slot(e).state() == Slot::kLoop && !g.slot(e).will_play(); }

void press_records_and_selects() {
    Gui g;
    start(g);
    click(g, 2);
    EXPECT(g.slot(2).state() == Slot::kArmed && fake::rows[0] == 2, "004g: E3 press arms loop 3 and selects it");
    EXPECT(g.slot(0).state() == Slot::kEmpty && g.slot(1).state() == Slot::kEmpty && g.slot(3).state() == Slot::kEmpty,
           "004g: ...and no other loop");
    EXPECT(popped("loop 3 rec"), "004g: ...popup \"loop 3 rec\"");
    click(g, 2);
    EXPECT(g.slot(2).state() == Slot::kEmpty, "004g: E3 again while armed cancels (as Aux 5 E4)");
    EXPECT(record_with(g, 1), "004g: E2 records loop 2 into a playing loop");
    EXPECT(fake::rows[0] == 1 && g.slot(1).length() == ::looper::bar_frames(2, 900), "004g: ...two bars, loop 2 selected");
}

void press_overdubs_then_plays() {
    Gui g;
    start(g);
    record_with(g, 0);
    fake::popups.clear();
    const u32 v = X::looper::engine.slot_version(0);
    click(g, 0);
    step(g, 400);
    EXPECT(g.slot(0).mode() == Slot::kDub && popped("loop 1 overdub"), "004g: E1 on a playing loop overdubs, popup \"loop 1 overdub\"");
    g.sound = true; step(g, 600); g.sound = false;
    click(g, 0);
    step(g, 100);
    EXPECT(g.slot(0).mode() == Slot::kPlay && popped("loop 1 play"), "004g: E1 again plays (the overdub kept), popup \"loop 1 play\"");
    EXPECT(X::looper::engine.slot_version(0) != v, "004g: ...the overdub changed the loop");
}

void shift_mutes_and_hold_clears() {
    Gui g;
    start(g);
    record_with(g, 3);
    fake::popups.clear();
    click(g, 3, 150, true);
    EXPECT(muted(g, 3) && popped("loop 4 muted"), "004g: Shift + E4 mutes loop 4, popup \"loop 4 muted\"");
    click(g, 3, 150, true);
    EXPECT(g.slot(3).will_play() && g.slot(3).mode() == Slot::kPlay && popped("loop 4 unmuted"), "004g: Shift + E4 again unmutes it");
    // Shift + press while overdubbing: the overdub ends kept, and the loop mutes.
    click(g, 3);
    step(g, 400);
    g.sound = true; step(g, 300); g.sound = false;
    const u32 v = X::looper::engine.slot_version(3);
    click(g, 3, 150, true);
    step(g, 100);
    EXPECT(muted(g, 3) && X::looper::engine.slot_version(3) != v, "004g: Shift + press on an overdub keeps it and mutes");
    // A muted loop held 2 s: cleared, never playing on the way.
    fake::popups.clear();
    bool played = false;
    fake::engine_keys = kPage | 8u;
    for (u32 k = 0; k < 2300 * 44100 / 64000; ++k) { step(g, 1); played = played || g.slot(3).will_play(); }
    fake::engine_keys = kPage;
    ms(g, 100);
    EXPECT(g.slot(3).state() == Slot::kEmpty && !played, "004g: E4 held 2 s on a muted loop clears it, without unmuting first");
    EXPECT(popped("loop 4 cleared"), "004g: ...popup \"loop 4 cleared\"");
    // A muted loop tapped: plays.
    record_with(g, 1);
    click(g, 1, 150, true);
    EXPECT(muted(g, 1), "004g: loop 2 muted");
    fake::popups.clear();
    click(g, 1);
    step(g, 50);
    EXPECT(g.slot(1).will_play() && g.slot(1).mode() == Slot::kPlay && popped("loop 2 play"), "004g: E2 tapped on a muted loop plays it");
    // Shift + press on an empty loop does nothing.
    click(g, 0, 150, true);
    EXPECT(g.slot(0).state() == Slot::kEmpty && popped("loop 1 empty"), "004g: Shift + E1 on an empty loop does nothing (popup says so)");
}

void hold_undoes() {
    Gui g;
    start(g);
    record_with(g, 0);
    click(g, 0); step(g, 400);
    g.sound = true; step(g, 700); g.sound = false;
    click(g, 0); step(g, 300);
    EXPECT(g.slot(0).undo_available(), "004g: an overdub made from E1 can be undone");
    fake::popups.clear();
    click(g, 0, 2300);
    step(g, 200);
    EXPECT(!g.slot(0).undo_available() && g.slot(0).mode() == Slot::kPlay && g.slot(0).state() == Slot::kLoop,
           "004g: E1 held 2 s on a playing loop undoes (the loop keeps playing)");
    EXPECT(popped("loop 1 undo/redo"), "004g: ...popup \"loop 1 undo/redo\"");
    click(g, 0, 2300);
    step(g, 200);
    EXPECT(g.slot(0).undo_available(), "004g: held again: redo");
}

void ignored_off_page() {
    Gui g;
    start(g);
    fake::engine_keys = 1u;   // not the engine page (the SDK gives 0 there; any bit without 31 is ignored too)
    ms(g, 200); fake::engine_keys = kPage; ms(g, 60);
    EXPECT(g.slot(0).state() == Slot::kEmpty, "004g: off the engine page, E1 does nothing");
    beat = false;
    ms(g, 700);
    click(g, 0);
    EXPECT(g.slot(0).state() == Slot::kEmpty, "004g: Looper screen not drawing (another machine), E1 does nothing");
    beat = true;
    ms(g, 50);
    click(g, 0);
    EXPECT(g.slot(0).state() == Slot::kArmed, "004g: back on the Looper screen, E1 works");
}

void others_still_work() {
    Gui g;
    start(g);
    // Commands and transport share the side frames: the tempo still arrives.
    g.bpm = 1200;
    for (u32 i = 0; i < 8; ++i) { click(g, i & 1u, 30); }
    ms(g, 1500);
    EXPECT(X::looper::gui_clock.bpm_x10 == 1200 && X::looper::gui_clock.playing, "004g: tempo and play still reach the audio side between commands");
    EXPECT(g.slot(0).state() == Slot::kEmpty && g.slot(1).state() == Slot::kEmpty, "004g: four quick press pairs per loop: each arms then cancels (no command lost or doubled)");
    // The Aux 5 E4 press (the live word's button) still works on the selected loop.
    fake::rows[0] = 2;
    step(g, 3);
    g.press();
    EXPECT(g.slot(2).state() == Slot::kArmed, "004g: Aux 5 E4 still arms the selected loop");
    g.press();
    EXPECT(g.slot(2).state() == Slot::kEmpty, "004g: ...and cancels");
    // The Metronome + Record chord drives the same button (live_input::button).
    EXPECT(X::looper::gui_sender.bpm == 1200, "004g: the GUI sender still runs");
}

void stopped_transport() {
    Gui g;
    start(g);
    record_with(g, 0);
    g.stop();
    step(g, 300);
    click(g, 0, 150, true);
    EXPECT(!g.slot(0).will_play() && g.slot(0).state() == Slot::kLoop, "004g: sequencer stopped: Shift + E1 mutes loop 1 for the next start");
    click(g, 0, 150, true);
    EXPECT(g.slot(0).will_play(), "004g: ...and again unmutes it");
    fake::popups.clear();
    click(g, 0);
    EXPECT(!g.slot(0).will_play() && popped("loop 1 muted"), "004g: stopped: E1 press toggles whether it plays on start (as Aux 5 E4)");
    g.play();
    step(g, 2000);
    EXPECT(g.slot(0).mode() == Slot::kStop, "004g: ...so it stays silent when the sequencer starts");
}

void double_press_mutes() {
    Gui g;
    start(g);
    record_with(g, 2);
    fake::popups.clear();
    click(g, 2, 60);
    click(g, 2, 60);
    step(g, 100);
    EXPECT(muted(g, 2) && popped("loop 3 muted"), "004g: E3 pressed twice quickly mutes loop 3 (as the Aux 5 double click), popup \"loop 3 muted\"");
    click(g, 2);
    EXPECT(g.slot(2).will_play(), "004g: ...one press plays it again");
}

void run() {
    press_records_and_selects();
    press_overdubs_then_plays();
    shift_mutes_and_hold_clears();
    hold_undoes();
    ignored_off_page();
    others_still_work();
    stopped_transport();
    double_press_mutes();
    fake::engine_keys = 0;
}
}
