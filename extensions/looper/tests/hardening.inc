// 004c hardening: the device's paths end to end through the extension (GUI tick,
// side frames one block late, the audio side's own transport dead), for the cases
// a live session can hit: the sequencer already playing, a tempo change, a fast
// stop and start, an input restart mid-loop, lost worker jobs while saving.
namespace hard {
namespace X = opxy::extensions;
struct Gui {
    ::looper::messages::Input p = {};
    long long frames = 0, play_frame = -1, tick_offset = 0;
    u32 bpm = 900;
    std::vector<u32> unused;
    u32 in_flight = 0, k_gui = 0;
    bool sound = false;
    i32 buf[128];
    double peak = 0;
    u32 ms0 = 0;
    Gui() {
        p.choices[0] = 0; p.choices[1] = 2; p.choices[2] = 15; p.choices[3] = 15; p.choices[4] = 2; p.choices[5] = 0; p.choices[6] = 1;
        ms0 = fake::ms + 100000;
        in_flight = X::looper::input_controls.message(p.choices, 0);
    }
    long long ticks() const {
        return play_frame < 0 ? tick_offset : tick_offset + (frames - play_frame) * bpm * 96 / (600LL * 44100);
    }
    void block() {
        fake::ms = ms0 + static_cast<u32>(frames * 1000 / 44100);
        fake::gui_bpm = bpm;
        if (++k_gui % 3 == 0) {
            fake::gui_ticks = static_cast<u32>(ticks());
            X::looper::input_tick();
        }
        live_input::Parameters packet{};
        packet.performance = in_flight;
        in_flight = X::looper::input_controls.message(p.choices, 0);
        X::looper::prepare_input(packet);
        for (u32 i = 0; i < 128; ++i) buf[i] = sound ? vl(frames + i / 2) * 128 : 0;
        X::looper::process_input(buf);
        if (!sound) for (u32 i = 0; i < 128; ++i) peak = std::max(peak, std::fabs(static_cast<double>(buf[i])));
        frames += 64;
        ++fake::block_no;
        fake::run();
    }
    void blocks(u32 n) { for (u32 k = 0; k < n; ++k) block(); }
    void play(long long from_ticks = 0) { fake::gui_playing = true; play_frame = frames; tick_offset = from_ticks; }
    void stop() { tick_offset = ticks(); fake::gui_playing = false; play_frame = -1; }
    void press() { fake::sender.button(true); blocks(60); fake::sender.button(false); blocks(2); }
    const Slot& slot(u32 i) const { return X::looper::engine.slot(i); }
    template <class F> bool until(F done, u32 max_blocks) { for (u32 k = 0; k < max_blocks; ++k) { if (done()) return true; block(); } return done(); }
};
void fresh() {
    using Eng = decltype(X::looper::engine);
    fake::run(true);
    new (&X::looper::engine) Eng();
    fake::side_on = false;
    fake::gui_playing = false;
    fake::gui_ticks = 0;
    X::looper::gui_sender = X::looper::GuiSender();
    X::looper::gui_clock = X::looper::GuiClock();
    X::looper::own_clock = X::looper::OwnClock();
    X::looper::baseline = false;
    X::looper::reset_input();
}
// The GUI bar line nearest to now, in ticks from it (0 on the line).
long long off_line(const Gui& g) { const long long t = g.ticks() % 384; return t > 192 ? 384 - t : t; }

void playing_at_boot() {
    fresh();
    Gui g;
    g.play(5 * 384 + 200);   // the sequencer has been running for 5 bars when the looper starts
    u32 waited = 0;
    while (!X::looper::engine.playing() && waited < 200) { g.block(); ++waited; }
    EXPECT(X::looper::engine.playing() && waited < 60, "004c: sequencer already playing at start: the looper follows within 60 blocks");
    g.blocks(500);
    g.press();
    EXPECT(g.until([&] { return g.slot(0).state() == Slot::kRecording; }, 8000), "004c: a take starts while joined mid-song");
    EXPECT(off_line(g) <= 8, "004c: ...on a GUI bar line");
    g.sound = true;
    EXPECT(g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 8000), "004c: and closes into a loop");
    g.sound = false;
    EXPECT(off_line(g) <= 8 && g.slot(0).length() == ::looper::bar_frames(2, 900), "004c: exactly two bars, ending on a line");
}

void tempo_change() {
    fresh();
    Gui g;
    g.p.choices[1] = 1;   // 1 bar
    g.play();
    g.blocks(100);
    g.press();
    g.sound = true;
    g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 8000);
    g.sound = false;
    const u32 L = g.slot(0).length();
    EXPECT(L == ::looper::bar_frames(1, 900), "004c: a 1-bar loop at 90");
    // The tempo goes to 120 while it plays: the GUI sends it, the loop keeps its length.
    g.tick_offset = g.ticks(); g.play_frame = g.frames; g.bpm = 1200;
    g.blocks(3000);
    EXPECT(g.slot(0).length() == L && g.slot(0).mode() == Slot::kPlay, "004c: tempo change mid-loop: the loop keeps its length and plays");
    EXPECT(X::looper::gui_clock.bpm_x10 == 1200, "004c: the new tempo reaches the audio side");
    g.p.choices[0] = 1;   // slot 2
    g.press();
    g.sound = true;
    g.until([&] { return g.slot(1).state() == Slot::kLoop; }, 12000);
    g.sound = false;
    EXPECT(g.slot(1).length() == ::looper::bar_frames(1, 1200), "004c: the next take uses the new tempo");
    // Back to 90: the first loop matches its tempo again and realigns on its own start.
    g.tick_offset = g.ticks(); g.play_frame = g.frames; g.bpm = 900;
    g.blocks(6000);
    EXPECT(g.slot(0).mode() == Slot::kPlay && g.slot(0).length() == L, "004c: back at the loop's tempo it plays on");
}

void fast_stop_start() {
    fresh();
    Gui g;
    g.p.choices[1] = 2;   // 2 bars
    g.play();
    g.blocks(100);
    g.press();
    g.sound = true;
    g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 12000);
    g.sound = false;
    g.blocks(2000);
    // Stop and start again within one GUI tick of each other (a quick double tap):
    // the audio side must still restart its bar count and the loop from the top.
    while (g.k_gui % 3 != 2) g.block();   // the next block has a GUI tick: it sees the stop
    g.stop();
    g.block();
    g.play();
    bool restarted = false;
    for (u32 k = 0; k < 200 && !restarted; ++k) {
        g.block();
        restarted = X::looper::engine.playing() && X::looper::engine.bar_count() == 0 && g.slot(0).position() < 4096;
    }
    EXPECT(restarted, "004c: a quick stop and start restarts the bar count and the loop from its top");
    g.blocks(20000);
    // Afterwards the loop's top is on the GUI's 2-bar lines.
    const u32 L = g.slot(0).length();
    const long long gt = g.ticks() % 768;
    const long long expect = gt * static_cast<long long>(L) / 768;
    long long d = std::llabs(static_cast<long long>(g.slot(0).position()) - expect);
    d = std::min<long long>(d, L - d);
    EXPECT(d < 600, "004c: after a quick restart the loop stays on the GUI's bars");
}

void input_restart_mid_loop() {
    fresh();
    Gui g;
    g.p.choices[1] = 1;
    g.play();
    g.blocks(100);
    g.press();
    g.sound = true;
    g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 8000);
    g.sound = false;
    g.blocks(1000);
    // Monitoring off and on (or the source changed): the input restarts.
    X::looper::reset_input();
    g.peak = 0;
    g.blocks(2000);
    EXPECT(g.slot(0).state() == Slot::kLoop && g.slot(0).mode() == Slot::kPlay && g.peak > 100000,
           "004c: an input restart mid-loop: the loop plays on");
    const u32 L = g.slot(0).length();
    const long long gt = g.ticks() % 384;
    const long long expect = gt * static_cast<long long>(L) / 384;
    long long d = std::llabs(static_cast<long long>(g.slot(0).position()) - expect);
    d = std::min<long long>(d, L - d);
    EXPECT(d < 600, "004c: ...and stays on the GUI's bars");
}

void lost_save_jobs() {
    namespace keys = opxy::extensions::keys;
    card_reset(false);
    fresh();
    Gui g;
    static std::string shown;
    struct Show { static void f(const char* t) { shown = t; } };
    const X::Actions actions(nullptr, &Show::f);
    g.p.choices[1] = 1; fake::rows[0] = 0;
    g.play();
    g.blocks(100);
    g.press();
    g.sound = true;
    g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 8000);
    g.sound = false;
    g.blocks(500);
    // The main board's worker drops the prepare job: the save must not stay stuck.
    fake::popup.clear();
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    fake::queue.clear();   // lost
    bool done = g.until([&] { return !fake::popup.empty(); }, 40000);   // ~58 s
    EXPECT(done && fake::popup.compare(0, 6, "saved ") == 0, "004c: a lost prepare job is posted again and the save completes");
    // A lost poll job: the answer is still picked up.
    fake::popup.clear();
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    bool dropped = false;
    fake::delay = 5;   // jobs wait a few blocks, so a posted poll can be lost
    for (u32 k = 0; k < 40000 && fake::popup.empty(); ++k) {
        if (!dropped && X::looper::gui_save == X::looper::kWaiting && X::looper::polling) {
            std::vector<fake::Job> keep;
            for (auto& j : fake::queue) if (j.f != X::looper::poll_job) keep.push_back(j);
            dropped = keep.size() != fake::queue.size();
            fake::queue = keep;
        }
        g.block();
    }
    fake::delay = 0;
    EXPECT(dropped && fake::popup.compare(0, 6, "saved ") == 0, "004c: a lost poll job is posted again and the answer arrives");
    EXPECT(X::looper::gui_save == X::looper::kIdle, "004c: the GUI is free for the next save");
}

void run_all() {
    playing_at_boot();
    tempo_change();
    fast_stop_start();
    input_restart_mid_loop();
    lost_save_jobs();
}
}
