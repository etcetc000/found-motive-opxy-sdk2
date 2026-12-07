// 004h: the Looper screen's encoder turns (E1 loop, E2 length, E3 direction, E4
// level), 1/2 bar loops, reverse (bar-locked, click-free, overdub and undo safe, the
// WAV forward), and the settings saved with the set (old sets still load).
namespace turns {
namespace X = opxy::extensions;
namespace m = opxy::looper_mirror;
using hard::Gui;
using controls::kPage;
using controls::click;
namespace lp = opxy::looper_project;
std::vector<u32> contents(const Slot& s) { std::vector<u32> v(s.length()); for (u32 k = 0; k < s.length(); ++k) v[k] = s.sample(k); return v; }
std::vector<u32> backwards(std::vector<u32> v) { std::reverse(v.begin(), v.end()); return v; }
const u32 kRev = ::looper::kSlotRev << 2, kFwd = ::looper::kSlotFwd << 2;

// ---- The engine alone (Sim) ----
// The largest step between neighbouring output samples (left) over `seconds`.
i32 largest_step(Sim& sim, double seconds, i32& prev) {
    i32 worst = 0;
    const long long n = static_cast<long long>(seconds * R / B);
    for (long long b = 0; b < n; ++b) {
        sim.step();
        for (u32 i = 0; i < B; ++i) {
            const i32 d = std::abs(sim.out[2 * i] - prev);
            if (d > worst) worst = d;
            prev = sim.out[2 * i];
        }
    }
    return worst;
}

void half_bar() {
    static E e;
    Sim sim(e);
    sim.s.dry = 0;
    sim.playing = true;
    sim.run(0.3);
    sim.select(0, 0);   // the length row's first choice: 1/2 bar
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 4);
    const Slot& sl = e.slot(0);
    EXPECT(sl.state() == Slot::kLoop && sl.half() && sl.loop_bars() == 1 && sl.length() == ::looper::bar_frames(1, 1200) / 2,
           "004h: a 1/2 bar take is exactly half a bar");
    EXPECT(sl.name_bars() == 0, "004h: ...named as 1/2 bar");
    // Its start is a downbeat: the content matches the input from the take's start.
    const long long start = locate_start(sim, 0);
    EXPECT(start >= 0 && content_matches(sim, 0, start, ::looper::fade, sl.length()), "004h: ...recorded from the downbeat, frame for frame");
    sim.check_phase = true;
    sim.downbeats = sim.bad_phase = sim.worst_phase = 0;
    sim.run(12);
    EXPECT(sim.downbeats >= 5 && sim.bad_phase == 0, "004h: a 1/2 bar loop stays on the bar grid (at every downbeat it is at its top)");
    // Mid-bar it is half way through its second pass of the bar.
    sim.check_phase = false;
    sim.select(1, 2);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(1).state() == Slot::kLoop; }, 8);
    sim.run(3);
    const Slot& two = e.slot(1);
    const u32 p0 = sl.position(), p1 = two.position() % (two.length() / 2);
    const u32 d = p0 > p1 ? p0 - p1 : p1 - p0;
    EXPECT(std::min(d, sl.length() - d) < 2 * B, "004h: ...and beside a 2-bar loop it goes round twice a bar, in step");
    char name[64];
    ::looper::save_name(name, sizeof name, 0, 0, 1200, 1);
    EXPECT(std::string(name) == "loop-1-1_2bar-120bpm-001.wav", "004h: a 1/2 bar WAV's name has no slash: loop-1-1_2bar-120bpm-001.wav");
    ::looper::save_name(name, sizeof name, 1, 4, 1200, 2);
    EXPECT(std::string(name) == "loop-2-4bars-120bpm-002.wav", "004h: ...other names as before");
}

void reverse_plays_backwards() {
    static E e;
    Sim sim(e);
    sim.s.dry = 0;
    sim.smooth = true;
    sim.playing = true;
    sim.run(0.3);
    sim.select(0, 1);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 6);
    sim.run(0.5);   // dry 0: only the loop is heard
    const Slot& sl = e.slot(0);
    const std::vector<u32> fwd = contents(sl);
    i32 prev = sim.out[2 * (B - 1)];
    const i32 forward_step = largest_step(sim, 4.2, prev);   // two passes, the wrap included
    const u32 resyncs = sl.resyncs();
    sim.cmd = kRev;
    const i32 switch_step = largest_step(sim, 1.0, prev);
    EXPECT(sl.reverse_wanted() && sl.reversed() && !sl.reversing(), "004h: E3 reverses the loop within a second");
    EXPECT(contents(sl) == backwards(fwd), "004h: ...it plays exactly the recorded audio backwards");
    const i32 wrap_step = largest_step(sim, 4.2, prev);
    // The sine's own largest step: 2 pi 220 / 44100 of its peak.
    const i32 natural = static_cast<i32>(2 * 3.14159265358979 * 220 / R * 12000 * 128);
    EXPECT(forward_step <= natural + natural / 20, "004h: (the forward loop is a clean sine, wrap included)");
    EXPECT(switch_step <= forward_step + forward_step / 10, "004h: the switch is click-free (no step larger than the loop's own)");
    EXPECT(wrap_step <= forward_step + forward_step / 10, "004h: the reversed loop's wrap is click-free");
    std::printf("reverse clicks: largest output step forward %d, at the switch %d, reversed with its wrap %d\n", forward_step, switch_step, wrap_step);
    EXPECT(sl.mode() == Slot::kPlay && sl.play_gain() == ::looper::unity && sl.resyncs() == resyncs, "004h: ...it keeps playing on the bar grid (no resync)");
    sim.check_phase = true;
    sim.downbeats = sim.bad_phase = 0;
    sim.run(6);
    EXPECT(sim.downbeats >= 2 && sim.bad_phase == 0, "004h: reversed, still bar-locked");
    std::vector<u32> copy(sl.length());
    sl.copy(copy.data(), 0, sl.length());
    EXPECT(copy == fwd, "004h: a save copies it forward (the WAV is the audio as recorded)");
    sim.cmd = kFwd;
    sim.run(1);
    EXPECT(!sl.reversed() && contents(sl) == fwd, "004h: forward again: the original");
    sim.cmd = kFwd;
    sim.run(0.2);
    EXPECT(!sl.reversed() && contents(sl) == fwd, "004h: forward while forward does nothing");
    // Stopped transport: it turns round at once (silent), ready for the start.
    sim.playing = false;
    sim.run(0.5);
    sim.cmd = kRev;
    sim.run(0.5);
    EXPECT(sl.reversed() && contents(sl) == backwards(fwd), "004h: reversed while the sequencer is stopped");
    // An empty loop keeps E3 for its take: the take plays backwards once recorded.
    sim.playing = true;
    sim.smooth = false;
    sim.cmd = kRev | 2u;
    sim.run(0.1);
    sim.select(2, 1);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(2).state() == Slot::kLoop; }, 6);
    sim.run(1);
    const Slot& three = e.slot(2);
    EXPECT(three.reverse_wanted() && three.reversed() && three.mode() == Slot::kPlay, "004h: E3 on an empty loop: its take plays reversed");
}

void overdub_and_undo_reversed() {
    static E e;
    Sim sim(e);
    sim.s.dry = 0;
    sim.playing = true;
    sim.run(0.3);
    sim.select(0, 1);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 6);
    sim.run(0.5);
    const Slot& sl = e.slot(0);
    const std::vector<u32> fwd = contents(sl);
    sim.cmd = kRev;
    sim.run(1);
    EXPECT(contents(sl) == backwards(fwd), "004h: reversed");
    sim.press();   // overdub into the reversed loop (what you hear)
    sim.run(1.2);
    sim.press();
    sim.run(1);
    const std::vector<u32> dubbed = contents(sl);
    EXPECT(sl.reversed() && sl.mode() == Slot::kPlay && dubbed != backwards(fwd) && sl.undo_available(),
           "004h: an overdub on a reversed loop records into what you hear (and can be undone)");
    sim.cmd = kFwd;
    sim.run(1);
    EXPECT(contents(sl) == backwards(dubbed), "004h: forward again plays the whole thing the other way, overdub included (tape flip)");
    sim.hold();
    sim.run(1);
    EXPECT(contents(sl) == fwd && sl.redo_available(), "004h: undo after turning round gives back the loop before the overdub");
    sim.hold();
    sim.run(1);
    EXPECT(contents(sl) == backwards(dubbed), "004h: ...and redo the overdub");
    // E3 while overdubbing: the overdub ends (kept), then it turns round.
    sim.press();
    sim.run(0.8);
    EXPECT(sl.mode() == Slot::kDub, "004h: overdubbing");
    sim.cmd = kRev;
    sim.run(1.5);
    EXPECT(sl.mode() == Slot::kPlay && sl.reversed() && !sl.reversing(), "004h: E3 while overdubbing ends the overdub, then reverses");
    // Never during a take or with a clear pending; a cleared loop starts again forward.
    sim.hold();   // undo
    sim.run(1);
    sim.double_press();   // mute
    sim.run(0.3);
    sim.hold();   // a muted loop held: cleared
    sim.run(0.5);
    EXPECT(sl.state() == Slot::kEmpty && !sl.reversed() && sl.reverse_wanted(), "004h: a cleared loop keeps E3's choice for its next take");
}

void reverse_cpu() {
    static E e;
    Sim sim(e);
    sim.s = ::looper::defaults();
    sim.playing = true;
    const u32 bars[4] = {16, 8, 4, 2};
    for (u32 i = 0; i < 4; ++i) { sim.select(i, bars[i]); sim.press(); }
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 80);
    sim.run(1);
    static i32 src[128], buf[128];
    for (u32 i = 0; i < 128; ++i) src[i] = vl(i) * 128;
    const Transport t0 = {1200, sim.ticks(), true};
    auto time = [&](u32 n, u32 cmd, std::vector<double>& out, bool only_reversing) {
        Transport t = t0;
        for (u32 b = 0; b < n; ++b) {
            t.ticks96 = t0.ticks96 + static_cast<u32>(b * 64ull * 1200 * 96 / (600 * 44100));
            const Button bt = {0, false, false, 0, b == 0 ? cmd : 0u};
            const bool rev = e.slot(0).reversing();
            const auto begin = std::chrono::steady_clock::now();
            e.prepare(sim.s, t, bt);
            std::memcpy(buf, src, sizeof buf);
            e.process(buf);
            const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
            if (!only_reversing || rev) out.push_back(ns);
        }
    };
    std::vector<double> plain, flipping;
    for (int run = 0; run < 3; ++run) {
        time(800, 0, plain, false);
        time(1400, kRev, flipping, true);
        time(1400, kFwd, flipping, true);
    }
    std::sort(plain.begin(), plain.end());
    std::sort(flipping.begin(), flipping.end());
    const double ref = reference_ns();
    const double base = plain[plain.size() / 2], during = flipping.empty() ? 0 : flipping[flipping.size() / 2];
    const double extra = during > base ? (during - base) / ref * 590 : 0;
    EXPECT(!flipping.empty() && flipping.size() >= 6 * 600, "004h: a 16-bar loop turns round over about 690 blocks (1 s)");
    std::printf("reverse CPU: four loops playing (16, 8, 4, 2 bars) %.0f Blackfin instructions a block; while the 16-bar one turns round "
                "(%zu blocks, %.1f s) about %.0f more (median, host-timed), %.1f %% of the block; 1024 frame pair swaps a block\n",
                base / ref * 590, flipping.size() / 6, flipping.size() / 6 * 64.0 / 44100, extra, extra / 5803.52);
    EXPECT(during < base * 3 + 2000, "004h: reversing costs a bounded few percent of a block");
}

// ---- Through the GUI (the hook stock's turn handling calls) ----
void sync(Gui& g, u32 n) {
    for (u32 k = 0; k < n; ++k) {
        g.p.choices[1] = fake::rows[1];   // the SDK's live word carries the rows
        g.p.choices[2] = fake::rows[2];
        controls::step(g, 1);
    }
}
void wait(Gui& g, u32 millis) { sync(g, millis * 44100 / 64000 + 1); }
bool turn(Gui& g, u32 e, i32 steps) {
    const m::EngineTurn hook = m::engine_turn();
    const bool took = hook && hook(4, e, steps);
    wait(g, 40);
    return took;
}
void start(Gui& g) {
    controls::start(g);
    fake::rows[1] = 2; fake::rows[2] = 15;
    std::memset(fake::banked, 0, sizeof fake::banked);
    wait(g, 50);
}
bool popped(const std::string& t) { return controls::popped(t); }

void turns_on_the_screen() {
    Gui g;
    start(g);
    EXPECT(turn(g, 0, 1) && fake::rows[0] == 1 && popped("loop 2"), "004h: E1 turned right selects loop 2, popup \"loop 2\"");
    turn(g, 0, 1); turn(g, 0, 3); turn(g, 0, 1);
    EXPECT(fake::rows[0] == 3 && popped("loop 4"), "004h: ...on to loop 4, where it stops (no wrap)");
    turn(g, 0, -1); turn(g, 0, -1); turn(g, 0, -1); turn(g, 0, -1);
    EXPECT(fake::rows[0] == 0 && popped("loop 1"), "004h: E1 left back to loop 1, where it stops");
    EXPECT(((m::mirror()[1] >> 1) & 3u) == 0, "004h: ...the screen's selected loop follows");
    fake::popups.clear();
    turn(g, 1, -1);
    EXPECT(fake::rows[1] == 1 && popped("loop 1: 1 bar"), "004h: E2 left: loop 1: 1 bar");
    turn(g, 1, -1);
    EXPECT(fake::rows[1] == 0 && popped("loop 1: 1/2 bar"), "004h: ...then loop 1: 1/2 bar");
    turn(g, 1, -1);
    EXPECT(fake::rows[1] == 0 && g.slot(0).bars_setting == 0, "004h: ...the shortest (the audio side has it)");
    EXPECT((m::mirror()[2] & m::kNextHalf) != 0, "004h: ...the ring's \"next\" says 1/2");
    // Record the 1/2 bar loop from E1's press.
    click(g, 0);
    g.sound = true;
    g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 20000);
    g.sound = false;
    wait(g, 300);
    EXPECT(g.slot(0).half() && g.slot(0).length() == ::looper::bar_frames(1, 900) / 2, "004h: E1 records a 1/2 bar loop");
    fake::popups.clear();
    turn(g, 1, 1); turn(g, 1, 1); turn(g, 1, 1);
    EXPECT(fake::rows[1] == 3 && popped("loop 1 next take 4 bars") && g.slot(0).half() && g.slot(0).bars_setting == 4,
           "004i: E2 on a recorded loop: it keeps its length; the popup says only the next take: \"loop 1 next take 4 bars\"");
    fake::popups.clear();
    turn(g, 2, 1);
    wait(g, 300);
    EXPECT(popped("loop 1 reverse") && g.slot(0).reversed() && (m::mirror()[2] & m::kReverse), "004h: E3 right: loop 1 reverse (the ring shows it)");
    turn(g, 2, 1);
    wait(g, 300);
    EXPECT(g.slot(0).reversed(), "004h: ...right again stays reverse");
    turn(g, 2, -1);
    wait(g, 300);
    EXPECT(popped("loop 1 forward") && !g.slot(0).reversed(), "004h: E3 left: loop 1 forward");
    fake::popups.clear();
    turn(g, 3, -3);
    wait(g, 100);
    EXPECT(fake::rows[2] == 12 && popped("loop 1 vol 80") && g.slot(0).level_index == 12 && g.slot(0).level_target == ::looper::level_steps[12],
           "004h: E4 left 3: loop 1 vol 80 (the Aux 5 level row, so its Shift page agrees)");
    turn(g, 3, 8); turn(g, 3, 8);
    EXPECT(fake::rows[2] == 15 && popped("loop 1 vol 100"), "004h: ...up to 100, where it stops");
    // Not on the Looper screen, or not its engine page: the turn is stock's.
    controls::beat = false;
    wait(g, 700);
    EXPECT(!turn(g, 0, 1) && fake::rows[0] == 0, "004h: Looper screen not drawing: turns go to stock");
    controls::beat = true;
    fake::engine_keys = 0;
    wait(g, 50);
    EXPECT(!turn(g, 3, 1) && fake::rows[2] == 15, "004h: off the engine page: turns go to stock");
    fake::engine_keys = kPage;
    wait(g, 50);
    EXPECT(turn(g, 0, 1) && fake::rows[0] == 1, "004h: back: turns work");
    turn(g, 0, -1);
}

void turns_never_press() {
    Gui g;
    start(g);
    controls::record_with(g, 0);
    fake::popups.clear();
    // Turning E4 with E1 held: ignored; the press is the press 004g made (overdub), and
    // the 2 s hold no longer fires.
    fake::engine_keys = kPage | 1u;
    wait(g, 150);
    EXPECT(turn(g, 3, -4) && fake::rows[2] == 15, "004h: a turn while an encoder is held is taken and ignored");
    wait(g, 2400);
    fake::engine_keys = kPage;
    wait(g, 300);
    EXPECT(!popped("loop 1 undo/redo") && !popped("loop 1 vol 73"), "004h: ...and the hold did not fire");
    click(g, 0);   // ends the overdub the press began
    wait(g, 300);
    const u32 version = X::looper::engine.slot_version(0);
    // Turns alone, any amount: no loop changes state.
    for (u32 k = 0; k < 40; ++k) { turn(g, 3, k & 1 ? 2 : -2); turn(g, 1, k & 1 ? 1 : -1); }
    wait(g, 300);
    EXPECT(g.slot(0).state() == Slot::kLoop && g.slot(0).mode() == Slot::kPlay && X::looper::engine.slot_version(0) == version &&
           g.slot(1).state() == Slot::kEmpty, "004h: turns never press (40 back-and-forth turns: nothing records, overdubs or stops)");
}

// ---- Saved with the set ----
namespace sv = ::sets;
::looper::SetFile set_file(const std::string& key) { return autosave::read(key); }
const ::looper::SetEntry* entry(const ::looper::SetFile& f, u32 slot) {
    for (u32 i = 0; i < f.count && i < 4; ++i) if (f.e[i].slot == slot) return &f.e[i];
    return nullptr;
}
// As the SDK publishes the rows the GUI holds (after a load sets them).
void follow_rows(Gui& g) { g.p.choices[0] = fake::rows[0]; g.p.choices[1] = fake::rows[1]; g.p.choices[2] = fake::rows[2]; }

void saved_with_the_set() {
    sv::card_with_projects();
    sv::power_cycle();
    X::looper::engine_keys = X::looper::EngineKeys();
    Gui g;
    sv::hook_load(sv::kWorkspace);
    g.blocks(300);
    sv::open_project(g, "/projects/song.xy");
    sv::hook_save(sv::kWorkspace);
    g.blocks(300);
    g.play();
    g.blocks(200);
    EXPECT(sv::record(g, 0, 1), "004h: loop 1, 2 bars");
    // Loop 2 at 1/2 bar (the length row's first choice).
    sv::select(g, 1, 0);
    g.press();
    g.sound = true;
    g.until([&] { return g.slot(1).state() == Slot::kLoop; }, 20000);
    g.sound = false;
    g.blocks(200);
    EXPECT(g.slot(1).half(), "004h: loop 2, 1/2 bar");
    // Loop 1: level 80 and reversed; loop 2's length row moved on to 4 (for its next take).
    sv::select(g, 0, 2);
    g.p.choices[2] = 12;
    g.blocks(3);
    X::looper::engine_keys.send(::looper::kSlotRev, 0);
    g.blocks(800);
    sv::select(g, 1, 3);
    g.p.choices[2] = 15;
    g.blocks(3);
    EXPECT(g.slot(0).reversed() && g.slot(0).level_index == 12 && g.slot(1).bars_setting == 4, "004h: settings made");
    const std::vector<u32> one = contents(g.slot(0)), two = contents(g.slot(1));
    EXPECT(sv::minus(g) == "saved 2 loops", "004h: Metronome + minus saves both");
    const std::string key = lp::shared().key;
    const ::looper::SetFile f = set_file(key);
    const ::looper::SetEntry* a = entry(f, 0);
    const ::looper::SetEntry* b = entry(f, 1);
    EXPECT(f.version == 1 && a && b && std::string(b->name) == "song-2-1_2bar-90bpm-001.wav" && b->bars == 1,
           "004h: the set stays version 1; the 1/2 bar WAV is song-2-1_2bar-90bpm-001.wav (bars 1 for older looper versions)");
    const ::looper::Extras xa = a ? ::looper::get_extras(*a) : ::looper::Extras{}, xb = b ? ::looper::get_extras(*b) : ::looper::Extras{};
    EXPECT(xa.reverse && !xa.half && xa.level_index == 12 && xa.bars_index == 2 && !xb.reverse && xb.half && xb.level_index == 15 && xb.bars_index == 3,
           "004h: each loop's direction, 1/2 bar, length row and level ride in its entry");
    bool forward = a != nullptr;
    const std::string wav = kFolder + (a ? a->name : "");
    for (u32 k = 0; forward && k < one.size(); ++k) forward = wav_frame(wav, k) == one[one.size() - 1 - k];
    EXPECT(forward, "004h: the reversed loop's WAV is the audio forward");
    // Power off and on: everything comes back.
    sv::power_cycle();
    X::looper::engine_keys = X::looper::EngineKeys();
    std::memset(fake::banked, 0, sizeof fake::banked);
    fake::bank = 0; fake::rows[0] = 0; fake::rows[1] = 2; fake::rows[2] = 15;
    Gui h;
    sv::hook_load(sv::kWorkspace);
    EXPECT(sv::load_answer(h) == "loops loaded (2)", "004h: loops loaded (2)");
    h.blocks(1200);
    EXPECT(h.slot(0).reverse_wanted() && h.slot(0).reversed() && contents(h.slot(0)) == one, "004h: loop 1 back reversed, frame for frame");
    EXPECT(h.slot(0).level_index == 12 && h.slot(0).level_target == ::looper::level_steps[12] && h.slot(0).bars_setting == 2,
           "004h: ...at level 80, its length row as saved");
    EXPECT(h.slot(1).half() && h.slot(1).length() == ::looper::bar_frames(1, 900) / 2 && contents(h.slot(1)) == two && h.slot(1).bars_setting == 4,
           "004h: loop 2 back at 1/2 bar, its next take still 4 bars");
    EXPECT(fake::banked[0][1] == 2 && fake::banked[0][2] == 12 && fake::banked[1][1] == 3 && fake::banked[1][2] == 15 &&
           fake::rows[1] == 2 && fake::rows[2] == 12, "004h: the GUI's rows (Aux 5 Shift, E2, E4) take each loop's saved values");
    EXPECT(!X::looper::engine.dirty(), "004h: a loaded set counts as saved");
    follow_rows(h);
    h.blocks(5 * 44100 / 64);
    EXPECT(h.slot(0).level_index == 12 && !X::looper::engine.dirty(), "004h: ...and they stay once the rows reach the audio side");
    // Play: the restored 1/2 bar loop on the grid.
    h.play();
    h.blocks(3000);
    const u32 L = h.slot(1).length();
    const u32 expected = static_cast<u32>((h.ticks() % 384) * (2 * L) / 384) % L;
    const u32 pos = h.slot(1).position();
    const u32 d = pos > expected ? pos - expected : expected - pos;
    EXPECT(h.slot(1).mode() == Slot::kPlay && std::min(d, L - d) < ::looper::bar_frames(1, 900) / 16, "004h: the restored 1/2 bar loop plays on the bar grid");
    // A setting alone changed: the project switch's autosave rewrites the set, not the WAV.
    const u32 wavs = sv::wav_count();
    h.p.choices[0] = 0;
    h.p.choices[2] = 6;
    h.blocks(5);
    EXPECT(h.slot(0).level_index == 6 && X::looper::engine.dirty(), "004h: a level change makes the loops unsaved");
    sv::open_project(h, "/projects/other.xy");
    EXPECT(sv::settle(h), "004h: the switch settles");
    const ::looper::SetFile f2 = set_file(key);
    const ::looper::SetEntry* a2 = entry(f2, 0);
    EXPECT(a2 && a && std::string(a2->name) == a->name && ::looper::get_extras(*a2).level_index == 6 && ::looper::get_extras(*a2).reverse &&
           sv::wav_count() == wavs, "004h: the autosave on a project switch kept the WAV and saved the new level");
}

void old_sets_load() {
    sv::card_with_projects();
    sv::power_cycle();
    Gui g;
    sv::hook_load(sv::kWorkspace);
    g.blocks(300);
    sv::open_project(g, "/projects/song.xy");
    sv::hook_save(sv::kWorkspace);
    g.blocks(300);
    g.play();
    g.blocks(200);
    EXPECT(sv::record(g, 0, 1), "004h: a loop");
    EXPECT(sv::minus(g) == "saved 1 loop", "004h: saved");
    const std::string key = lp::shared().key;
    // The set as 004e-004g wrote it: nothing after the name.
    ::looper::SetFile f = set_file(key);
    for (u32 i = 0; i < f.count; ++i) for (u32 k = 44; k < 47; ++k) f.e[i].name[k] = 0;
    ::looper::seal(f);
    auto& bytes = fake::files[autosave::set_of(key)];
    std::memcpy(bytes.data(), &f, sizeof f);
    const std::vector<u32> one = contents(g.slot(0));
    sv::power_cycle();
    std::memset(fake::banked, 0, sizeof fake::banked);
    fake::rows[2] = 15;
    Gui h;
    sv::hook_load(sv::kWorkspace);
    EXPECT(sv::load_answer(h) == "loops loaded (1)", "004h: a 004g set loads");
    h.blocks(800);
    EXPECT(h.slot(0).state() == Slot::kLoop && !h.slot(0).reverse_wanted() && !h.slot(0).reversed() && !h.slot(0).half() &&
           contents(h.slot(0)) == one && h.slot(0).level_index == 15 && h.slot(0).loop_bars() == 2,
           "004h: ...forward, at the level it had, as before");
}


// ---- 004i: the cases a real project meets (hardware report on 004h) ----
// A project whose four loops were saved earlier, loaded when monitoring comes on: every
// slot is full, so a press is not a record press. Stopped sequencer: a press chooses
// whether the loop plays at Play ("muted"), Shift + press does the same; hold on a muted
// loop clears it; only then does a press record. All as 004g did (004g's README says so).
void loaded_loops_case() {
    sv::card_with_projects();
    sv::power_cycle();
    X::looper::engine_keys = X::looper::EngineKeys();
    Gui g;
    sv::hook_load(sv::kWorkspace);
    g.blocks(300);
    sv::open_project(g, "/projects/song.xy");
    sv::hook_save(sv::kWorkspace);
    g.blocks(300);
    g.play();
    g.blocks(200);
    for (u32 i = 0; i < 4; ++i) EXPECT(sv::record(g, i, 1), "004i: four loops recorded and saved");
    EXPECT(sv::minus(g) == "saved 4 loops", "004i: saved 4 loops");
    // Power off and on (stale 004g-size .loaded record on the card, as after flashing over 004g).
    sv::power_cycle();
    std::vector<unsigned char>& old = fake::files[kFolder + ".loaded"];
    old.assign(76, 0);
    fake::rows[0] = fake::bank = 0; fake::rows[1] = 2; fake::rows[2] = 15;
    controls::beat = true;
    X::looper::engine_keys = X::looper::EngineKeys();
    fake::engine_keys = kPage;
    Gui h;
    sv::hook_load(sv::kWorkspace);
    EXPECT(sv::load_answer(h) == "loops loaded (4)", "004i: loops loaded (4) even with a 76-byte .loaded left by 004g");
    controls::step(h, 400);
    for (u32 i = 0; i < 4; ++i) EXPECT(h.slot(i).state() == Slot::kLoop && h.slot(i).will_play(), "004i: all four slots hold loops, waiting for Play");
    // E2 on a full loop: not a length change; the popup says so plainly.
    fake::popups.clear();
    turn(h, 1, 1);
    EXPECT(popped("loop 1 next take 4 bars") || popped("loop 1 next take 8 bars"), "004i: E2 on a loop with audio: \"loop 1 next take N bars\"");
    // The sequencer is stopped: E1 pressed chooses "does not play at Play" (muted), as in 004g.
    fake::popups.clear();
    click(h, 0);
    EXPECT(!h.slot(0).will_play() && h.slot(0).state() == Slot::kLoop && popped("loop 1 muted"), "004i: stopped, loops full: E1 press mutes (it is no record press)");
    click(h, 0);
    EXPECT(h.slot(0).will_play(), "004i: ...pressed again it plays at Play");
    // Hold on a muted loop clears it; then a press records.
    click(h, 1, 150, true);
    EXPECT(!h.slot(1).will_play(), "004i: Shift + E2 mutes loop 2");
    fake::engine_keys = kPage | 2u;
    controls::ms(h, 2400);
    fake::engine_keys = kPage;
    controls::ms(h, 200);
    EXPECT(h.slot(1).state() == Slot::kEmpty, "004i: hold E2 2 s on the muted loop clears it");
    h.play();
    controls::step(h, 300);
    click(h, 1);
    EXPECT(h.slot(1).state() == Slot::kArmed, "004i: then E2 press arms it for recording");
    h.sound = true;
    h.until([&] { return h.slot(1).state() == Slot::kLoop; }, 40000);
    h.sound = false;
    EXPECT(h.slot(1).state() == Slot::kLoop, "004i: ...and it records");
    // Playing: E1 on a full playing loop overdubs.
    controls::step(h, 300);
    fake::popups.clear();
    click(h, 0);
    controls::step(h, 300);
    EXPECT(h.slot(0).mode() == Slot::kDub && popped("loop 1 overdub"), "004i: sequencer playing: E1 on a loop overdubs");
}

// A fresh project (nothing saved): every way to record, after turns have touched the rows.
void fresh_project_records() {
    Gui g;
    start(g);
    // Turns first (as in the report): E1 round the loops, E2, E4, E3 all touched.
    turn(g, 0, 1); turn(g, 0, -1); turn(g, 1, 1); turn(g, 1, -1); turn(g, 3, -1); turn(g, 3, 1); turn(g, 2, 1); turn(g, 2, -1);
    EXPECT(g.slot(0).state() == Slot::kEmpty && fake::rows[0] == 0, "004i: turns leave every loop empty");
    fake::popups.clear();
    click(g, 0);
    EXPECT(g.slot(0).state() == Slot::kArmed && popped("loop 1 rec"), "004i: plain E1 press arms loop 1 (never \"muted\")");
    EXPECT(!popped("loop 1 muted"), "004i: ...no muted popup");
    g.sound = true;
    g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 40000);
    g.sound = false;
    EXPECT(g.slot(0).state() == Slot::kLoop && g.slot(0).will_play(), "004i: it records and plays");
    // Shift + press on a playing loop mutes it, again unmutes.
    controls::step(g, 200);
    fake::popups.clear();
    click(g, 0, 150, true);
    EXPECT(!g.slot(0).will_play() && popped("loop 1 muted"), "004i: Shift + E1 mutes it");
    click(g, 0, 150, true);
    EXPECT(g.slot(0).will_play() && popped("loop 1 unmuted"), "004i: Shift + E1 again unmutes");
    // Metronome + Record (the chord's button) on an empty loop records.
    fake::rows[0] = 2; fake::bank = 2;
    controls::step(g, 5);
    g.press();
    EXPECT(g.slot(2).state() == Slot::kArmed, "004i: Metronome + Record (button) arms the selected empty loop");
    g.sound = true;
    g.until([&] { return g.slot(2).state() == Slot::kLoop; }, 40000);
    g.sound = false;
    EXPECT(g.slot(2).state() == Slot::kLoop, "004i: ...and records");
    // Turns after recording: the loop is untouched by E1 select.
    turn(g, 0, 1);
    EXPECT(g.slot(2).state() == Slot::kLoop && g.slot(2).will_play(), "004i: turning E1 does not mute or stop anything");
}

void run() {
    half_bar();
    reverse_plays_backwards();
    overdub_and_undo_reversed();
    reverse_cpu();
    turns_on_the_screen();
    turns_never_press();
    fake::engine_keys = 0;
    saved_with_the_set();
    old_sets_load();
    loaded_loops_case();
    fresh_project_records();
}
}
