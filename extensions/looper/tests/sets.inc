// 004e: loop sets. Metronome + minus saves every loop as the open project's set; the
// project opening again (after a power cut too) brings them back. Driven end to end:
// the SDK's project hooks (the same code, project.hpp), the GUI tick, the
// card, both workers and the audio side with its own transport dead (hard::Gui).
namespace sets {
namespace X = opxy::extensions;
namespace lp = opxy::looper_project;
using hard::Gui;
namespace keys = opxy::extensions::keys;
// The hooks' file calls, as stock's own project code makes them (not the audio block).
struct Files : X::looper::Pool {
    static bool measure(const char* path, u32& bytes, u32& crc) {
        if (!fake::files.count(path)) return false;
        const auto& d = fake::files[path];
        bytes = static_cast<u32>(d.size());
        crc = ::looper::check_of(d.data(), bytes + 4);
        return true;
    }
    static void barrier() {}
};
u32 saves_made = 0;
void hook_load(const std::string& path) {
    fake::in_job = true;
    u32 bytes = 0, crc = 0;
    const bool m = Files::measure(path.c_str(), bytes, crc);
    const bool workspace = lp::workspace(path.c_str());
    X::looper::hooks.projectFile({path.c_str(), false, m, bytes, crc, fake::generation + (workspace ? 0u : 1u)});
    if (workspace) X::looper::activate(X::activeProjectToken());
    fake::in_job = false;
}
// Stock writes the project, then the hook runs.
void hook_save(const std::string& path) {
    fake::in_job = true;
    const std::string body = "project " + path + " " + std::to_string(++saves_made);
    fake::files[path] = std::vector<unsigned char>(body.begin(), body.end());
    u32 bytes = 0, crc = 0;
    const bool m = Files::measure(path.c_str(), bytes, crc);
    X::looper::hooks.projectFile({path.c_str(), true, m, bytes, crc, fake::generation});
    fake::in_job = false;
}
// Stock opening a project: its file is loaded (the hook), then the swap moves the generation.
void open_project(Gui& g, const std::string& path) {
    const std::string prior = lp::shared().key;
    hook_load(path);
    g.blocks(30);
    EXPECT(prior == lp::shared().key, "deserialization alone cannot switch the active loop set");
    ++fake::generation;
    fake::tick();
}
void new_project(Gui& g) { (void)g; ++fake::generation; }
const std::string kWorkspace = "/projects/workspace.xy";
void card_with_projects() {
    card_reset(true);
    fake::folders["/projects"] = true;
}
// A power cut: every job lost, a new engine and GUI, the card kept.
void power_cycle() {
    fake::queue.clear();
    hard::fresh();
    X::looper::gui_save = X::looper::kIdle;
    X::looper::prepared = X::looper::polled = X::looper::polling = false;
    X::looper::gui_load = X::looper::kLoadIdle;
    X::looper::load_prepared = X::looper::load_polled = X::looper::load_polling = false;
    X::looper::project_started = X::looper::want_load = false;
    X::looper::staged_token = 0;
    X::looper::no_manifest = X::looper::copy_pending = X::looper::copy_failed = X::looper::copy_done = false;
    X::looper::gui_seq = 0;
    X::looper::gui_held_key[0] = 0;
    X::looper::later_text[0] = 0;
    lp::shared() = lp::Shared();
    fake::base_sum = fake::sum;
    fake::popups.clear();
}
void select(Gui& g, u32 slot, u32 bars_index) { g.p.choices[0] = slot; g.p.choices[1] = bars_index; fake::rows[0] = slot; g.blocks(3); }
bool record(Gui& g, u32 slot, u32 bars_index) {
    select(g, slot, bars_index + 1);
    g.press();
    g.sound = true;
    const bool ok = g.until([&] { return g.slot(slot).state() == Slot::kLoop; }, 20000);
    g.sound = false;
    g.blocks(200);
    return ok;
}
void mute(Gui& g, u32 slot) { select(g, slot, g.p.choices[1]); g.press(); g.press(); g.blocks(100); }
std::string minus(Gui& g, u32 max_blocks = 60000) {
    static std::string shown;
    struct Show { static void f(const char* t) { shown = t; } };
    const X::Actions actions(nullptr, &Show::f);
    fake::popup.clear();
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    if (shown != "saving loops") return "refused: " + shown;
    g.until([&] { return !fake::popup.empty(); }, max_blocks);
    return fake::popup;
}
// Runs until the load's answer or max_blocks: the last popup but the progress notes
// and the hint, once the GUI is idle and nothing waits to be shown (004f: an
// autosave's outcome comes first, the load's a moment later).
bool progress(const std::string& t) { return t == "loading loops" || t == "saving loops" || t == "loops load when Aux 5 is on"; }
std::string load_answer(Gui& g, u32 max_blocks = 20000) {
    size_t from = fake::popups.size();
    std::string got;
    g.until([&] {
        got.clear();
        for (size_t i = from; i < fake::popups.size(); ++i) if (!progress(fake::popups[i])) got = fake::popups[i];
        return !got.empty() && X::looper::gui_load == X::looper::kLoadIdle && !X::looper::later_text[0];
    }, max_blocks);
    return got;
}
bool saw(const std::string& text) { for (auto& t : fake::popups) if (t == text) return true; return false; }
bool settle(Gui& g) { return g.until([&] { return X::looper::gui_load == X::looper::kLoadIdle && !X::looper::want_load && !X::looper::engine.set_busy(); }, 20000); }
std::vector<u32> contents(const Slot& s) { std::vector<u32> v(s.length()); for (u32 k = 0; k < s.length(); ++k) v[k] = s.sample(k); return v; }
u32 wav_count() { u32 n = 0; for (auto& f : fake::files) n += f.first.size() > 4 && f.first.compare(f.first.size() - 4, 4, ".wav") == 0; return n; }

void memory_limited_gestures(u32 budget) {
    card_with_projects();
    power_cycle();
    fake::base_in_use = 4u << 20;
    Gui g;
    open_project(g, "/projects/song.xy");
    g.play();
    g.blocks(300);
    EXPECT(record(g, 0, 0) && minus(g) == "saved 1 loop", "prepare a loop for low-memory gestures");
    const auto before = contents(g.slot(0));
    power_cycle();
    Gui h;
    fake::base_in_use = opxy::worker::kPoolCapacity - opxy::worker::kPoolHeadroom - budget;
    open_project(h, "/projects/song.xy");
    EXPECT(load_answer(h) == "loops loaded (1)" && !h.slot(0).mem_undo, "reload without undo");
    settle(h);
    h.play();
    h.sound = true;
    h.blocks(400);
    EXPECT(opxy::looper_mirror::mirror()[2] & opxy::looper_mirror::kNoUndo,
           "the display knows that the loop has no undo history");
    h.press();
    h.press();
    h.blocks(400);
    EXPECT(h.slot(0).mode() == Slot::kStop && contents(h.slot(0)) == before,
           "double press to mute cannot overdub a slot without undo");
    h.press();
    h.blocks(400);
    fake::sender.button(true);
    h.blocks(1500);
    fake::sender.button(false);
    h.blocks(400);
    EXPECT(h.slot(0).mode() == Slot::kPlay && contents(h.slot(0)) == before,
           "holding for undo cannot overdub a slot without undo");
    h.press();
    X::looper::engine.reset();
    h.blocks(400);
    EXPECT(h.slot(0).mode() == Slot::kPlay && contents(h.slot(0)) == before,
           "a discontinuity cancels a pending overdub without committing input");
    h.press();
    EXPECT((contents(h.slot(0)) != before) == (budget == 900000),
           "only a reversible layer can capture audio during gesture detection");
    h.blocks(500);
    EXPECT(h.slot(0).mode() == Slot::kDub && contents(h.slot(0)) != before,
           "a confirmed single press still overdubs without undo");
}

void long_set_reload() {
    card_with_projects();
    power_cycle();
    Gui g;
    g.bpm = 1200;
    fake::base_in_use = 10u << 20;
    open_project(g, "/projects/song.xy");
    g.blocks(300);
    g.play();
    g.sound = true;
    for (u32 i = 0; i < 4; ++i) { select(g, i, 5); g.press(); }
    g.blocks(48000);
    g.sound = false;
    std::vector<u32> audio[4];
    for (u32 i = 0; i < 4; ++i) {
        EXPECT(g.slot(i).loop_bars() == 16 && g.slot(i).state() == Slot::kLoop, "record 16 bars in each slot");
        audio[i] = contents(g.slot(i));
    }
    const u32 held = fake::mine();
    fake::base_in_use = opxy::worker::kPoolCapacity - opxy::worker::kPoolHeadroom - held;
    EXPECT(minus(g).find("no memory") != std::string::npos && fake::mine() == held &&
           X::looper::engine.dirty(), "a failed snapshot keeps all four takes available for retry");
    fake::base_in_use = 10u << 20;
    EXPECT(minus(g) == "saved 4 loops", "retry after freeing snapshot memory");
    power_cycle();
    Gui h;
    h.bpm = 1200;
    fake::base_in_use = 10u << 20;
    open_project(h, "/projects/song.xy");
    EXPECT(load_answer(h) == "loops loaded (4)", "reserve playback memory before allocating undo on reload");
    settle(h);
    for (u32 i = 0; i < 4; ++i)
        EXPECT(h.slot(i).state() == Slot::kLoop && contents(h.slot(i)) == audio[i],
               "restore each long loop frame for frame");
    EXPECT(fake::mine() <= ::looper::arena_cap, "long set stays within the Looper budget");

    power_cycle();
    Gui limited;
    limited.bpm = 1200;
    fake::base_in_use = opxy::worker::kPoolCapacity - opxy::worker::kPoolHeadroom - (18u << 20);
    open_project(limited, "/projects/song.xy");
    EXPECT(load_answer(limited) == "loaded 3, no memory 4", "limited memory loads the first three loops without undo");
    settle(limited);
    limited.blocks(2);
    namespace m = opxy::looper_mirror;
    EXPECT((m::mirror()[11] & m::kUnloaded) && !(m::mirror()[2] & m::kUnloaded),
           "only the deferred slot shows a saved recording");
    EXPECT(minus(limited) == "saved 3, kept 1", "a save after partial load keeps the unloaded recording");
    power_cycle();
    Gui restored;
    restored.bpm = 1200;
    fake::base_in_use = 10u << 20;
    open_project(restored, "/projects/song.xy");
    EXPECT(load_answer(restored) == "loops loaded (4)", "all four loops are still in the set");
    settle(restored);
    EXPECT(restored.slot(3).state() == Slot::kLoop && contents(restored.slot(3)) == audio[3],
           "partial load and save retain the last loop frame for frame");
}

void save_and_power_cycle() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);   // boot: the workspace, no set yet
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    hook_save(kWorkspace);   // stock keeps the workspace as the open project
    g.blocks(300);
    EXPECT(std::string(lp::shared().key).compare(0, 5, "song-") == 0, "004e: opening song.xy names its set song-<hash>");
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 1) && record(g, 2, 0), "004e: two loops (slot 1, 2 bars; slot 3, 1 bar)");
    mute(g, 2);
    EXPECT(g.slot(2).mode() == Slot::kStop && g.slot(0).mode() == Slot::kPlay, "004e: loop 3 muted, loop 1 playing");
    const std::vector<u32> one = contents(g.slot(0)), three = contents(g.slot(2));
    EXPECT(X::looper::engine.dirty(), "004e: new loops are unsaved");
    EXPECT(minus(g) == "saved 2 loops", "004e: Metronome + minus saves both loops");
    EXPECT(!X::looper::engine.dirty(), "004e: ...and they count as saved");
    const std::string key = lp::shared().key;
    EXPECT(fake::files.count(kFolder + "sets/" + key + ".set") && wav_frames(kFolder + "song-1-2bars-90bpm-001.wav") == ::looper::bar_frames(2, 900) &&
           wav_frames(kFolder + "song-3-1bar-90bpm-001.wav") == ::looper::bar_frames(1, 900),
           "004e: the set and one WAV per loop, named for the project");
    EXPECT(fake::files.count("/projects/workspace.fml"), "004e: the workspace sidecar names the set at once");
    // Power off and on, the sequencer stopped: the workspace opens and the loops come back.
    power_cycle();
    Gui h;
    hook_load(kWorkspace);
    EXPECT(std::string(lp::shared().key) == key, "004e: after a power cut the workspace sidecar gives the set's key back");
    const std::string said = load_answer(h);
    EXPECT(saw("loading loops") && said == "loops loaded (2)", "004e: popups: loading loops, then loops loaded (2)");
    EXPECT(h.slot(0).state() == Slot::kLoop && h.slot(2).state() == Slot::kLoop && h.slot(1).state() == Slot::kEmpty &&
           h.slot(3).state() == Slot::kEmpty, "004e: each loop back in its own slot");
    EXPECT(contents(h.slot(0)) == one && contents(h.slot(2)) == three, "004e: frame for frame the loops that were saved");
    EXPECT(h.slot(0).loop_bars() == 2 && h.slot(2).loop_bars() == 1 && h.slot(0).loop_bpm_x10() == 900, "004e: bars and recorded tempo restored");
    EXPECT(h.slot(0).will_play() && !h.slot(2).will_play(), "004e: loop 1 waits to play with the sequencer, loop 3 stays muted");
    EXPECT(!X::looper::engine.dirty(), "004e: a loaded set counts as saved");
    // Play: in sync on the bar grid from the first bar.
    h.play();
    h.blocks(4000);
    const u32 L = h.slot(0).length();
    const u32 expected = static_cast<u32>(((X::looper::engine.bar_count() % 2) * 384 + h.ticks() % 384) * (L / 2) / 384);
    const u32 pos = h.slot(0).position();
    const u32 d = pos > expected ? pos - expected : expected - pos;
    EXPECT(h.slot(0).mode() == Slot::kPlay && h.slot(0).play_gain() == ::looper::unity && std::min(d, L - d) < ::looper::bar_frames(1, 900) / 8,
           "004e: the restored loop plays with the sequencer, locked to the bar grid");
    EXPECT(h.slot(2).mode() == Slot::kStop, "004e: the muted loop stays muted");
    // Saved again with nothing changed: no new WAVs.
    const u32 wavs = wav_count();
    EXPECT(minus(h) == "saved 2 loops" && wav_count() == wavs, "004e: saving an unchanged set writes no new WAVs");
}

void project_switches() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0) && record(g, 1, 0), "004e: two loops in song");
    EXPECT(minus(g) == "saved 2 loops", "004e: saved");
    // Another project with no set: the looper empties and gives its memory back.
    fake::popups.clear();
    open_project(g, "/projects/other.xy");
    EXPECT(load_answer(g) == "loops cleared", "004e: opening a project with no set clears the loops (popup)");
    settle(g);
    EXPECT(g.slot(0).state() == Slot::kEmpty && g.slot(1).state() == Slot::kEmpty && fake::mine() == 0, "004e: ...and frees every byte");
    // Unsaved loops in other, then back to song: they're dropped, song's set returns.
    EXPECT(record(g, 3, 0), "004e: a loop recorded in other, not saved");
    fake::popups.clear();
    open_project(g, "/projects/song.xy");
    EXPECT(load_answer(g) == "loops loaded (2)" && saw("saved 1 loop"), "004f: back to song: other's new loop is saved to other first, then song's set loads");
    settle(g);
    EXPECT(g.slot(0).state() == Slot::kLoop && g.slot(1).state() == Slot::kLoop && g.slot(3).state() == Slot::kEmpty, "004e: song's two loops, not other's");
    // Unsaved loops and a project with no set: the popup says they're gone.
    EXPECT(record(g, 2, 0), "004e: a third loop in song, not saved");
    fake::popups.clear();
    open_project(g, "/projects/other.xy");
    EXPECT(load_answer(g) == "loops loaded (1)" && saw("saving loops") && saw("saved 3 loops"), "004f: switching away saves song's loops first (other has its one)");
    settle(g);
    // song again: the saved two, not the unsaved third.
    open_project(g, "/projects/song.xy");
    load_answer(g);
    settle(g);
    EXPECT(g.slot(2).state() == Slot::kLoop && g.slot(0).state() == Slot::kLoop, "004f: song comes back with the third loop the autosave kept");
    // An empty project and nothing to clear: no popup at all.
    open_project(g, "/projects/blank.xy");
    settle(g);
    fake::popups.clear();
    open_project(g, "/projects/third.xy");
    settle(g);
    g.blocks(3000);
    EXPECT(fake::popups.empty(), "004e: nothing to clear and nothing to load: no popup");
}

void first_save_as(bool reopen) {
    card_with_projects();
    power_cycle();
    Gui g;
    open_project(g, "/projects/empty.xy");
    g.play();
    g.blocks(300);
    if (reopen) {
        EXPECT(record(g, 0, 0), "record before naming a copy");
        open_project(g, "/projects/empty.xy");
        settle(g);
        EXPECT(g.slot(0).state() == Slot::kLoop, "same project keeps the unsaved recording");
    }
    hook_save("/projects/first.xy");
    g.blocks(300);
    EXPECT(!X::looper::copy_failed && (reopen || record(g, 0, 0)) && minus(g) == "saved 1 loop",
           "Save As before first recording permits a loop save");
}

void occupied_destination(bool backup, bool unnamed = false) {
    card_with_projects();
    power_cycle();
    Gui g;
    open_project(g, "/projects/existing.xy");
    g.play();
    g.blocks(300);
    EXPECT(record(g, 0, 0) && minus(g) == "saved 1 loop", "prepare an existing destination");
    const std::string target = kFolder + "sets/" + lp::shared().key + ".set";
    const auto saved = fake::files.at(target);
    if (unnamed) new_project(g);
    else open_project(g, "/projects/empty.xy");
    g.blocks(300);
    settle(g);
    if (unnamed) EXPECT(!lp::shared().key[0] && record(g, 1, 0), "unsaved loop in unnamed project");
    const auto audio = unnamed ? contents(g.slot(1)) : std::vector<u32>{};
    const std::string source = lp::shared().key;
    if (backup) {
        fake::files[target + ".bak"] = saved;
        fake::files.erase(target);
    }
    hook_save("/projects/existing.xy");
    g.blocks(300);
    EXPECT(X::looper::copy_failed && source == lp::shared().key &&
           fake::files.at(target + (backup ? ".bak" : "")) == saved,
           "empty Save As cannot inherit or overwrite an existing set or backup");
    hook_save("/projects/unused.xy");
    g.blocks(300);
    EXPECT(!X::looper::copy_failed && source != lp::shared().key, "a new destination clears the conflict");
    if (unnamed) {
        EXPECT(minus(g) == "saved 1 loop", "save the recording after retry");
        power_cycle();
        Gui h;
        open_project(h, "/projects/unused.xy");
        EXPECT(load_answer(h) == "loops loaded (1)" && h.slot(1).state() == Slot::kLoop &&
               contents(h.slot(1)) == audio, "the retry restores the original recording frame for frame");
    }
}

void transient_missing_set() {
    card_with_projects();
    power_cycle();
    Gui g;
    open_project(g, "/projects/source.xy");
    g.play();
    g.blocks(300);
    EXPECT(record(g, 0, 0) && minus(g) == "saved 1 loop", "save a source before a temporary read error");
    const std::string source = kFolder + "sets/" + lp::shared().key + ".set";
    const auto saved = fake::files.at(source);
    power_cycle();
    Gui fresh;
    fake::fail_read_open = source;
    open_project(fresh, "/projects/source.xy");
    fresh.blocks(1000);
    fake::fail_read_open.clear();
    EXPECT(X::looper::no_manifest, "failed read opens on both processors simulate a missing set");
    fake::files[source + ".bak"] = saved;
    fake::files.erase(source);
    hook_save("/projects/after.xy");
    fresh.blocks(300);
    const std::string target = kFolder + "sets/" + lp::shared().key + ".set";
    EXPECT(target != source && fake::files[source] == saved && fake::files[target] == saved &&
           !X::looper::no_manifest, "Save As rechecks the recovered card and copies the restored backup");
}

void new_project_and_rename() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0), "004e: a loop in song");
    EXPECT(minus(g) == "saved 1 loop", "004e: saved");
    // New project (no load hook, only the generation): cleared, and no key.
    fake::popups.clear();
    new_project(g);
    EXPECT(load_answer(g) == "loops cleared" && !lp::shared().key[0], "004e: a new project clears the looper and has no set");
    settle(g);
    EXPECT(record(g, 1, 0), "004e: a loop in the new project");
    EXPECT(minus(g) == "saved 1 loop" && std::string(lp::shared().key).compare(0, 4, "new-") == 0, "004e: saving an unnamed project makes a new- set");
    const std::string minted = lp::shared().key;
    const std::vector<unsigned char> minted_set = fake::files[kFolder + "sets/" + minted + ".set"];
    // Its first name (Save As fresh.xy): the set comes along.
    hook_save("/projects/fresh.xy");
    g.blocks(300);
    const std::string named = lp::shared().key;
    EXPECT(named.compare(0, 6, "fresh-") == 0 && fake::files.count(kFolder + "sets/" + named + ".set") &&
           fake::files[kFolder + "sets/" + named + ".set"] == minted_set && !fake::files.count(kFolder + "sets/" + minted + ".set") &&
           !fake::files.count(kFolder + "sets/.keep"),
           "004f: naming the project moves its set to the new name (nothing else shares it, so no .keep)");
    // Switch away and open fresh.xy: its loop is back.
    open_project(g, "/projects/song.xy");
    load_answer(g);
    settle(g);
    EXPECT(g.slot(0).state() == Slot::kLoop && g.slot(1).state() == Slot::kEmpty, "004e: song has its own loop");
    open_project(g, "/projects/fresh.xy");
    EXPECT(load_answer(g) == "loops loaded (1)", "004e: the renamed project loads its loop");
    settle(g);
    EXPECT(g.slot(1).state() == Slot::kLoop && g.slot(0).state() == Slot::kEmpty, "004e: in slot 2, where it was");
    // Save As song2.xy from song: both keep their set (they share the WAVs until either saves).
    open_project(g, "/projects/song.xy");
    load_answer(g);
    settle(g);
    const std::string source = lp::shared().key;
    const std::string index = ::looper::keep_file;
    auto& names = fake::files[index];
    names.assign(::looper::name_bytes, 0);
    names[0] = 'a';
    const auto original_names = names;
    fake::fail_read_open = index;
    hook_save("/projects/song2.xy");
    g.blocks(300);
    fake::fail_read_open.clear();
    EXPECT(X::looper::copy_failed && names == original_names, "an unreadable protection index blocks Save As");
    names.pop_back();
    hook_save("/projects/song2.xy");
    g.blocks(300);
    EXPECT(X::looper::copy_failed && names.size() == ::looper::name_bytes - 1, "a truncated name blocks Save As");
    names = original_names;
    fake::fail_rename = X::looper::kCopyTemporary;
    hook_save("/projects/song2.xy");
    hook_save(kWorkspace);
    lp::Sidecar pending{};
    std::memcpy(&pending, fake::files.at("/projects/workspace.fml").data(), sizeof pending);
    EXPECT(source == pending.key, "workspace during Save As retains the committed key");
    g.blocks(300);
    fake::fail_rename.clear();
    EXPECT(saw("loops: Save As failed, retry") && X::looper::copy_failed && source == lp::shared().key &&
           source == X::looper::gui_held_key, "a failed copy keeps its original binding");
    hook_save("/projects/song2.xy");
    g.blocks(300);
    EXPECT(!X::looper::copy_failed && source != lp::shared().key &&
           std::string(lp::shared().key) == X::looper::gui_held_key, "retry Save As before reopening the copied set");
    open_project(g, "/projects/fresh.xy");
    load_answer(g);
    settle(g);
    open_project(g, "/projects/song2.xy");
    EXPECT(load_answer(g) == "loops loaded (1)", "004e: a Save As copy opens with the loops too");
    settle(g);
}

void damaged_files() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0) && record(g, 1, 0), "004e: two loops");
    EXPECT(minus(g) == "saved 2 loops", "004e: saved");
    const std::string key = lp::shared().key;
    const std::string set = kFolder + "sets/" + key + ".set";
    const std::string w1 = kFolder + "song-1-1bar-90bpm-001.wav", w2 = kFolder + "song-2-1bar-90bpm-001.wav";
    const auto good1 = fake::files[w1], good_set = fake::files[set];
    auto reopen = [&]() {
        open_project(g, "/projects/other.xy");
        load_answer(g);
        settle(g);
        fake::popups.clear();
        open_project(g, "/projects/song.xy");
        const std::string a = load_answer(g);
        settle(g);
        return a;
    };
    fake::files.erase(w1);
    EXPECT(reopen() == "loaded 1, 1 missing", "004e: a deleted WAV: the rest load, the popup says one is missing");
    EXPECT(g.slot(0).state() == Slot::kEmpty && g.slot(1).state() == Slot::kLoop, "004e: ...its slot stays empty");
    fake::files[w1] = good1;
    fake::files[w1][22] = 1;   // mono: not the looper's format
    EXPECT(reopen() == "loaded 1, 1 unreadable", "004e: a WAV in another format is refused");
    fake::files[w1] = good1;
    fake::files[w1].resize(good1.size() - 400);   // cut short (a card pulled mid-copy)
    EXPECT(reopen() == "loaded 1, 1 unreadable" && fake::mine() == g.slot(1).mem_bytes, "004e: a short WAV is refused and its memory given back");
    fake::files[w1] = good1;
    fake::files[set][20] ^= 0xff;
    EXPECT(reopen() == "saved loops unreadable" && g.slot(0).state() == Slot::kEmpty && g.slot(1).state() == Slot::kEmpty,
           "004e: a damaged set: popup, and the looper is left empty");
    fake::files[set] = std::vector<unsigned char>(good_set.begin(), good_set.begin() + 100);
    EXPECT(reopen() == "saved loops unreadable", "004e: a set cut short too");
    fake::files[set] = good_set;
    EXPECT(reopen() == "loops loaded (2)", "004e: repaired: both load");
    // Full card: the save fails and the set on the card stays as it was.
    EXPECT(record(g, 2, 0), "004e: a third loop");
    fake::card_bytes = fake::used() + 1000;
    const std::string said = minus(g);
    EXPECT(said == "loop 3 not saved: card full?" && fake::files[set] == good_set, "004e: card full: says so, and keeps the old set");
    EXPECT(X::looper::engine.dirty(), "004e: ...and the loops still count as unsaved");
    fake::card_bytes = 1u << 30;
    for (const char* tmp : {::looper::save_temporary, ::looper::set_temporary}) {
        fake::fail_close = tmp;
        const auto response = minus(g);
        fake::fail_close.clear();
        EXPECT(response.find("not saved") != std::string::npos && fake::files.at(set) == good_set &&
               X::looper::engine.dirty(), "a buffered write failure keeps the previous set");
    }
    fake::fail_rename = ::looper::set_temporary;
    const auto response = minus(g);
    fake::fail_rename.clear();
    EXPECT(response.find("not saved") != std::string::npos && fake::files.at(set) == good_set &&
           X::looper::engine.dirty(), "failed set replacement restores the previous set");
    EXPECT(minus(g) == "saved 3 loops", "004e: with room again, the save works");
    // Simulate loss of power after moving the old manifest, before publishing its replacement.
    fake::files[set + ".bak"] = fake::files.at(set);
    fake::files.erase(set);
    // No memory for the loops on load.
    open_project(g, "/projects/other.xy");
    load_answer(g);
    settle(g);
    fake::base_in_use = 0x03f00000u - (8u << 20) - fake::mine();
    open_project(g, "/projects/song.xy");
    const auto retry_answer = load_answer(g);
    EXPECT(fake::files.count(set) && !fake::files.count(set + ".bak"), "restore interrupted manifest replacement");
    EXPECT(retry_answer == "loaded 0, no memory 1 2 3", "004e: no memory: popup, nothing half loaded");
    settle(g);
    fake::base_in_use = 4u << 20;
    EXPECT(fake::mine() == 0, "004e: ...and nothing held");
}

void monitoring_off_and_lost_jobs() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0), "004e: a loop");
    EXPECT(minus(g) == "saved 1 loop", "004e: saved");
    open_project(g, "/projects/other.xy");
    load_answer(g);
    settle(g);
    // Aux 5 off (the audio side not running) while song opens: the GUI waits and hints.
    fake::popups.clear();
    hook_load("/projects/song.xy");
    ++fake::generation;
    for (u32 k = 0; k < 9000; ++k) {   // ~18 s of GUI ticks only
        fake::ms += 2;
        if (k % 3 == 0) { fake::tick(); }
        fake::run(true);
    }
    EXPECT(!saw("loading loops") && saw("loops load when Aux 5 is on"), "004f: Aux 5 off: no progress from the audio side, a hint after 10 s");
    EXPECT(g.slot(0).state() == Slot::kEmpty, "004e: ...nothing loads without the audio side");
    // Save refused meanwhile, with a reason.
    static std::string shown;
    struct Show { static void f(const char* t) { shown = t; } };
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), X::Actions(nullptr, &Show::f));
    EXPECT(shown == "loading loops: is Aux 5 on?", "004e: a save while loops wait to load is refused with the reason");
    // Aux 5 on again: the loops load.
    X::looper::reset_input();
    EXPECT(load_answer(g) == "loops loaded (1)" && g.slot(0).state() == Slot::kLoop, "004e: Aux 5 on: the loops load");
    settle(g);
    // Lost poll jobs on the GUI side: the answer still arrives.
    open_project(g, "/projects/other.xy");
    load_answer(g);
    settle(g);
    fake::popups.clear();
    fake::delay = 5;
    hook_load("/projects/song.xy");
    g.blocks(30);
    ++fake::generation;
    bool dropped = false;
    std::string got;
    for (u32 k = 0; k < 20000 && got.empty(); ++k) {
        if (!dropped && X::looper::load_polling) {
            std::vector<fake::Job> keep;
            for (auto& j : fake::queue) if (j.f != X::looper::load_poll_job && j.f != X::looper::load_request_job) keep.push_back(j);
            dropped = keep.size() != fake::queue.size();
            fake::queue = keep;
        }
        g.block();
        for (auto& t : fake::popups) if (t != "loading loops") got = t;
    }
    fake::delay = 0;
    EXPECT(dropped && got == "loops loaded (1)", "004e: a lost GUI job is posted again and the load completes");
    settle(g);
    // Lost audio-side jobs (the engine's job) while loading: reposted, the load completes.
    open_project(g, "/projects/other.xy");
    load_answer(g);
    settle(g);
    fake::popups.clear();
    fake::delay = 3;
    hook_load("/projects/song.xy");
    ++fake::generation;
    u32 lost = 0;
    got.clear();
    for (u32 k = 0; k < 40000 && got.empty(); ++k) {
        if (lost < 3 && X::looper::engine.loading()) {
            const size_t before = fake::queue.size();
            std::vector<fake::Job> keep;
            for (auto& j : fake::queue) if (j.f != &decltype(X::looper::engine)::job) keep.push_back(j);
            lost += keep.size() != before;
            fake::queue = keep;
        }
        g.block();
        for (auto& t : fake::popups) if (t != "loading loops") got = t;
    }
    fake::delay = 0;
    EXPECT(lost >= 1 && got == "loops loaded (1)", "004e: lost worker jobs on the audio side are posted again");
}

void stale_requests_and_boot() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    hook_save(kWorkspace);
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0), "004e: a loop");
    EXPECT(minus(g) == "saved 1 loop", "004e: saved");
    // A request left on the card (power cut mid-save) is never run: only a flip reads it,
    // and the GUI writes its own request before each flip.
    const u32 wavs = wav_count();
    power_cycle();
    {
        ::looper::Request r = {};
        r.magic = ::looper::request_magic; r.seq = 4000; r.op = ::looper::kOpSave;
        ::looper::append(r.key, sizeof r.key, 0, "song-00000000");
        ::looper::seal(r);
        const unsigned char* b = reinterpret_cast<const unsigned char*>(&r);
        fake::files[std::string(::looper::request_file)] = std::vector<unsigned char>(b, b + sizeof r);
    }
    Gui h;
    h.blocks(5000);   // no GUI load yet (the boot load comes late)
    EXPECT(wav_count() == wavs && !fake::files.count(kFolder + "sets/song-00000000.set"), "004e: a stale save request is not run without Metronome + minus");
    hook_load(kWorkspace);
    EXPECT(load_answer(h) == "loops loaded (1)", "004e: the boot load comes after it and loads the set");
    // The workspace saved by stock (binding written), then a power cut: verified.
    hook_save(kWorkspace);
    power_cycle();
    Gui k;
    hook_load(kWorkspace);
    EXPECT(lp::shared().verified == 1 && load_answer(k) == "loops loaded (1)", "004e: a workspace stock saved: the sidecar's binding matches");
    // An unrelated workspace must not inherit a writable reference to this set.
    const std::string prior = lp::shared().key;
    const std::string original_path = kFolder + "sets/" + prior + ".set";
    const auto original = fake::files.at(original_path);
    const auto workspace = fake::files.at(kWorkspace);
    const auto sidecar = fake::files.at("/projects/workspace.fml");
    const std::string side = "/projects/workspace.fml";
    fake::in_job = true;
    fake::fail_close = side + ".tmp";
    lp::saved<Files>(lp::shared(), kWorkspace.c_str(), true, 1, 2);
    fake::fail_close.clear();
    EXPECT(lp::shared().binding_failed && fake::files.at(side) == sidecar, "failed close preserves the old binding");
    lp::shared().binding_failed = false;
    auto space = fake::card_bytes;
    fake::card_bytes = fake::used() + 1;
    lp::saved<Files>(lp::shared(), kWorkspace.c_str(), true, 1, 2);
    fake::card_bytes = space;
    EXPECT(lp::shared().binding_failed && fake::files.at(side) == sidecar, "short write preserves the old binding");
    fake::in_job = false;
    fake::files[side + ".bak"] = sidecar;
    fake::files.erase(side);
    hook_load(kWorkspace);
    EXPECT(lp::shared().verified && fake::files.at(side) == sidecar, "recover workspace binding after interrupted replacement");
    fake::files[kWorkspace][0] ^= 1; // Equal length, different checksum.
    power_cycle();
    Gui m;
    hook_load(kWorkspace);
    m.blocks(4000);
    EXPECT(!lp::shared().verified && !lp::shared().key[0] && saw("loops: check workspace") &&
           m.slot(0).state() == Slot::kEmpty, "ignore a stale binding and warn");
    m.play();
    m.blocks(200);
    EXPECT(record(m, 0, 0) && minus(m) == "saved 1 loop", "record in the replacement workspace");
    EXPECT(prior != lp::shared().key && fake::files.at(original_path) == original,
           "saving the replacement leaves the old set intact");
    fake::files[kWorkspace] = workspace;
    auto unbound = sidecar;
    std::fill(unbound.begin() + 4, unbound.begin() + 12, 0);
    fake::files["/projects/workspace.fml"] = unbound;
    power_cycle();
    hook_load(kWorkspace);
    EXPECT(lp::shared().detached && !lp::shared().key[0], "never overwrite an unbound Kit 056 set");
    Gui recovered;
    open_project(recovered, "/projects/song.xy");
    EXPECT(load_answer(recovered) == "loops loaded (1)", "the original named project recovers its loops");
    // No sidecar at all (never saved loops): no key, nothing loads, no popup.
    fake::files.erase("/projects/workspace.fml");
    power_cycle();
    Gui n;
    hook_load(kWorkspace);
    n.blocks(4000);
    EXPECT(!lp::shared().key[0] && fake::popups.empty() && n.slot(0).state() == Slot::kEmpty, "004e: no sidecar: an empty looper, silently");
    // A new project saved by stock as the workspace: its sidecar goes (no stale set at the next boot).
    hook_save(kWorkspace);
    EXPECT(!fake::files.count("/projects/workspace.fml"), "004e: a workspace saved with no set removes the sidecar");
}

void same_project_reopen() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    hook_save(kWorkspace);
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0), "004e: a loop");
    EXPECT(minus(g) == "saved 1 loop", "004e: saved");
    EXPECT(record(g, 1, 0), "004e: a second loop, not saved");
    const std::vector<u32> two = contents(g.slot(1));
    // The open project opened again, and stock reloading its workspace: nothing is lost.
    fake::popups.clear();
    open_project(g, "/projects/song.xy");
    settle(g);
    g.blocks(2000);
    EXPECT(fake::popups.empty() && g.slot(0).state() == Slot::kLoop && contents(g.slot(1)) == two && X::looper::engine.dirty(),
           "004e: reopening the open project keeps every loop, unsaved ones too, silently");
    hook_load(kWorkspace);
    settle(g);
    g.blocks(2000);
    EXPECT(fake::popups.empty() && g.slot(1).state() == Slot::kLoop, "004e: ...and so does a workspace reload of the same project");
    // A save pressed just as another project opens waits for that project's loops.
    static std::string shown;
    struct Show { static void f(const char* t) { shown = t; } };
    hook_load("/projects/other.xy");
    fake::tick();
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), X::Actions(nullptr, &Show::f));
    EXPECT(shown == "loading loops, wait", "004e: a save as another project opens is refused (it would save the old loops under the new name)");
    ++fake::generation;
    load_answer(g);
    settle(g);
    EXPECT(!fake::files.count(kFolder + "sets/" + std::string(lp::shared().key) + ".set"), "004e: ...and other has no set");
}

// The keys and names (project.hpp, engine.hpp).
void keys_and_names() {
    char k[lp::key_bytes], k2[lp::key_bytes];
    lp::key_of("/projects/My Song!.xy", k);
    lp::key_of("/projects/my song!.XY", k2);
    EXPECT(std::string(k).compare(0, 9, "my_song_-") == 0 && std::strlen(k) == 17 && std::string(k) == k2, "004e: key: name folded to [a-z0-9_-] plus a hash of the path, case folded");
    lp::key_of("/fat32/projects/Song.xy", k);
    lp::key_of("/projects/song.xy", k2);
    EXPECT(std::string(k) == k2, "004e: a volume prefix in the path names the same project");
    lp::key_of("/projects/a/b.xy", k);
    lp::key_of("/projects/c/b.xy", k2);
    EXPECT(std::string(k) != k2, "004e: the same name in two folders: two keys");
    lp::key_of("/projects/an extremely long project name.xy", k);
    EXPECT(std::strlen(k) == 25 && lp::valid_key(k), "004e: long names are cut to 16 characters");
    EXPECT(lp::workspace("/projects/workspace.xy") && lp::workspace("/fat32/projects/WORKSPACE.XY") && !lp::workspace("/projects/workspace2.xy"), "004e: the workspace by its file name");
    char side[64];
    EXPECT(lp::sidecar_path("/projects/workspace.xy", side, sizeof side) && std::string(side) == "/projects/workspace.fml", "004e: workspace.fml beside it");
    char name[20];
    ::looper::key_name("song-1a2b3c4d", name, sizeof name);
    EXPECT(std::string(name) == "song", "004e: WAV names use the project's name");
    ::looper::key_name("new-1a2b3c4d", name, sizeof name);
    EXPECT(std::string(name) == "new", "004e: ...an unnamed project's are new-...");
    EXPECT(::looper::key_ok("song-1a2b3c4d") && !::looper::key_ok("../x") && !::looper::key_ok(""), "004e: keys with a slash or empty are refused");
    {
        lp::Shared before = lp::shared();
        fake::in_job = true;
        lp::saved<Files>(lp::shared(), "/projects/song.xy.tmp", true, 1, 2);
        lp::loaded<Files>(lp::shared(), "/projects/notes.txt", false, 0, 0);
        fake::in_job = false;
        EXPECT(std::memcmp(&before, &lp::shared(), sizeof before) == 0, "004e: a path that isn't a .xy project changes nothing");
    }
    EXPECT(sizeof(::looper::SetFile) == 304 && sizeof(::looper::Request) == 96 && sizeof(::looper::Loaded) == 84 && sizeof(lp::Sidecar) == 52, "004e: file record sizes (004h: .loaded carries the rows)");
}

void run_all() {
    keys_and_names();
    memory_limited_gestures(600000);
    memory_limited_gestures(900000);
    long_set_reload();
    save_and_power_cycle();
    project_switches();
    first_save_as(false);
    first_save_as(true);
    occupied_destination(false);
    occupied_destination(true);
    occupied_destination(false, true);
    occupied_destination(true, true);
    transient_missing_set();
    new_project_and_rename();
    damaged_files();
    monitoring_off_and_lost_jobs();
    stale_requests_and_boot();
    same_project_reopen();
}
}
