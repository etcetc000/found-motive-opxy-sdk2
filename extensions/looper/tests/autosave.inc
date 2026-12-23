// 004f: opening another project first saves the open project's changed loops to it
// (under its own key, though stock's hook names the new project before the GUI's
// tick sees it), then loads; and after every save only the latest WAV of each loop
// stays, removed only once the new set is in place.
namespace autosave {
using namespace sets;
namespace X = opxy::extensions;
std::string set_of(const std::string& key) { return kFolder + "sets/" + key + ".set"; }
::looper::SetFile read(const std::string& key) {
    ::looper::SetFile s = {};
    auto& f = fake::files[set_of(key)];
    if (f.size() == sizeof s) std::memcpy(&s, f.data(), sizeof s);
    return s;
}
std::string name_in(const std::string& key, u32 slot) {
    const ::looper::SetFile s = read(key);
    for (u32 i = 0; i < s.count; ++i) if (s.e[i].slot == slot) return s.e[i].name;
    return "";
}
bool overdub(Gui& g, u32 slot) {
    const u32 v = X::looper::engine.slot_version(slot);
    select(g, slot, g.p.choices[1]);
    g.press();
    g.blocks(1500);
    g.press();
    g.blocks(300);
    return X::looper::engine.slot_version(slot) != v && g.slot(slot).state() == Slot::kLoop;
}
std::string key_now() { return lp::shared().key; }
size_t log_at(const std::string& line) {
    for (size_t i = 0; i < fake::card_log.size(); ++i) if (fake::card_log[i] == line) return i;
    return ~size_t(0);
}

void partial_load_autosave() {
    card_with_projects();
    power_cycle();
    Gui g;
    open_project(g, "/projects/song.xy");
    const std::string song = key_now();
    g.play();
    g.blocks(300);
    EXPECT(record(g, 0, 0) && record(g, 1, 0) && minus(g) == "saved 2 loops", "prepare two loops for a partial load");
    const std::string original = name_in(song, 1);
    const auto audio = contents(g.slot(1));
    power_cycle();
    Gui h;
    fake::base_in_use = opxy::worker::kPoolCapacity - opxy::worker::kPoolHeadroom - 600000u;
    open_project(h, "/projects/song.xy");
    EXPECT(load_answer(h) == "loaded 1, 1 no memory", "one slot is deferred");
    settle(h);
    fake::base_in_use = 4u << 20;
    h.play();
    EXPECT(record(h, 2, 0), "add a third loop after freeing memory");
    open_project(h, "/projects/other.xy");
    load_answer(h);
    settle(h);
    EXPECT(read(song).count == 3 && name_in(song, 1) == original && saw("saved 2, kept 1"),
           "autosave keeps the deferred WAV with the original set");
    EXPECT(record(h, 3, 0) && minus(h) == "saved 1 loop" && read(key_now()).count == 1,
           "a deferred entry never follows the next project");
    open_project(h, "/projects/song.xy");
    EXPECT(load_answer(h) == "loops loaded (3)" && contents(h.slot(1)) == audio,
           "the deferred loop returns after autosave and project changes");
}

void switch_saves_the_old_project() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    const std::string song = key_now();
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0) && record(g, 1, 0), "004f: two loops in song");
    EXPECT(minus(g) == "saved 2 loops", "004f: saved");
    const std::string w0 = name_in(song, 0), w1 = name_in(song, 1);
    const std::vector<u32> one = contents(g.slot(1));
    // A third loop, not saved, then other opens: stock's load hook has already named
    // other when the GUI sees it; the loops still go to song.
    EXPECT(record(g, 2, 0), "004f: a third loop, unsaved");
    const std::vector<u32> three = contents(g.slot(2));
    const u32 wavs = wav_count();
    fake::popups.clear();
    open_project(g, "/projects/other.xy");
    const std::string other = key_now();
    const std::string said = load_answer(g);
    settle(g);
    EXPECT(other != song && fake::files.count(set_of(song)) && !fake::files.count(set_of(other)),
           "004f: the autosave went to song's set, none was made for other");
    EXPECT(read(song).count == 3 && name_in(song, 0) == w0 && name_in(song, 1) == w1 && wav_count() == wavs + 1,
           "004f: song's set has all three; the two unchanged loops kept their WAVs, one new WAV");
    std::vector<std::string> shown;
    for (auto& t : fake::popups) if (t != "loading loops") shown.push_back(t);
    EXPECT(shown == std::vector<std::string>({"saving loops", "saved 3 loops", "loops cleared"}) && said == "loops cleared",
           "004f: popups: saving loops, saved 3 loops, then loops cleared");
    EXPECT(g.slot(0).state() == Slot::kEmpty && g.slot(2).state() == Slot::kEmpty && fake::mine() == 0, "004f: other starts empty, every byte back");
    // Back to song: all three, frame for frame.
    open_project(g, "/projects/song.xy");
    EXPECT(load_answer(g) == "loops loaded (3)", "004f: song opens with three loops");
    settle(g);
    EXPECT(contents(g.slot(1)) == one && contents(g.slot(2)) == three && !X::looper::engine.dirty(), "004f: the autosaved loop, frame for frame, and clean");
    // Nothing changed: switching saves nothing and writes nothing.
    const u32 calls = wav_count();
    const std::vector<unsigned char> before = fake::files[set_of(song)];
    fake::popups.clear();
    open_project(g, "/projects/other.xy");
    EXPECT(load_answer(g) == "loops cleared" && !saw("saving loops") && wav_count() == calls && fake::files[set_of(song)] == before,
           "004f: unchanged loops: no autosave, the set untouched");
    settle(g);
    // A muted loop that changed is saved muted.
    open_project(g, "/projects/song.xy");
    load_answer(g);
    settle(g);
    g.play();
    g.blocks(200);
    EXPECT(overdub(g, 0), "004f: loop 1 overdubbed");
    mute(g, 0);
    open_project(g, "/projects/other.xy");
    load_answer(g);
    settle(g);
    const ::looper::SetFile s = read(song);
    bool muted = false;
    for (u32 i = 0; i < s.count; ++i) if (s.e[i].slot == 0) muted = s.e[i].play == 0;
    EXPECT(muted && name_in(song, 0) != w0, "004f: the overdubbed loop saved as a new WAV, muted as it was");
}

void unnamed_and_new_projects() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    const std::string song = key_now();
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0), "004f: a loop in song");
    EXPECT(minus(g) == "saved 1 loop", "004f: saved");
    // A new project from song with a changed loop: song gets it first.
    EXPECT(overdub(g, 0), "004f: song's loop changed");
    fake::popups.clear();
    new_project(g);
    EXPECT(load_answer(g) == "loops cleared" && saw("saved 1 loop") && name_in(song, 0).find("-002") != std::string::npos,
           "004f: a new project: song's changed loop saved to song first, then the looper empties");
    settle(g);
    // Loops in the new project, never saved, then song opens: they land in a new- set.
    EXPECT(record(g, 1, 0), "004f: a loop in the unnamed project");
    std::string minted;
    for (auto& f : fake::files) if (f.first.compare(0, (kFolder + "sets/new-").size(), kFolder + "sets/new-") == 0) minted = f.first;
    EXPECT(minted.empty(), "004f: no new- set before the switch");
    fake::popups.clear();
    open_project(g, "/projects/song.xy");
    EXPECT(load_answer(g) == "loops loaded (1)" && saw("saved 1 loop"), "004f: the unnamed project's loop is saved, then song's loads");
    settle(g);
    for (auto& f : fake::files) if (f.first.compare(0, (kFolder + "sets/new-").size(), kFolder + "sets/new-") == 0) minted = f.first;
    bool wav = false;
    for (auto& f : fake::files) wav = wav || f.first.compare(0, (kFolder + "new-2-").size(), kFolder + "new-2-") == 0;
    EXPECT(!minted.empty() && wav && g.slot(1).state() == Slot::kEmpty && g.slot(0).state() == Slot::kLoop,
           "004f: it is on the card as a new- set and WAV (new-2-...); song's own loop is back");
    // Rapid switches with Aux 5 off: song changed, then other, then third open before
    // the audio side runs. The autosave still goes to song, not to other.
    EXPECT(overdub(g, 0), "004f: song's loop changed again");
    const std::string before = name_in(song, 0);
    hook_load("/projects/other.xy");
    ++fake::generation;
    fake::tick();
    const std::string other = key_now();
    for (u32 k = 0; k < 3000; ++k) { fake::ms += 2; if (k % 3 == 0) fake::tick(); fake::run(true); }
    hook_load("/projects/third.xy");
    ++fake::generation;
    for (u32 k = 0; k < 3000; ++k) { fake::ms += 2; if (k % 3 == 0) fake::tick(); fake::run(true); }
    load_answer(g, 40000);
    settle(g);
    EXPECT(name_in(song, 0) != before && !fake::files.count(set_of(other)) && g.slot(0).state() == Slot::kEmpty,
           "004f: switches while Aux 5 was off: the loops still went to song");
}

void save_as_then_switch(bool direct) {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/new-song.xy");
    const std::string song = key_now();
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0) && record(g, 1, 0), "004f: two loops in song");
    EXPECT(minus(g) == "saved 2 loops", "004f: saved");
    const std::vector<unsigned char> song_set = fake::files[set_of(song)];
    const std::string w0 = name_in(song, 0);
    // Save As song2: the copy shares song's WAVs, so they go into .keep.
    hook_save("/projects/song2.xy");
    g.blocks(300);
    const std::string song2 = key_now();
    EXPECT(song2 != song && fake::files.count(set_of(song2)) && fake::files.count(kFolder + "sets/.keep") &&
           fake::files[kFolder + "sets/.keep"].size() == 3 * ::looper::name_bytes, "004f: Save As copies the set and keeps both WAV names");
    // Return directly as well as through another project. The audio engine
    // still remembers the source key immediately after a GUI-side copy.
    const auto original = contents(g.slot(0));
    EXPECT(overdub(g, 0), "004f: loop 1 changed in song2");
    if (!direct) {
        open_project(g, "/projects/other.xy");
        load_answer(g);
        settle(g);
    }
    open_project(g, "/projects/new-song.xy");
    EXPECT(load_answer(g) == "loops loaded (2)", "004f: song still opens whole");
    settle(g);
    EXPECT(contents(g.slot(0)) == original, "source audio is unchanged after editing its copy");
    EXPECT(fake::files[set_of(song)] == song_set && name_in(song2, 0) != w0 && fake::files.count(kFolder + w0),
           "004f: the autosave went to song2; song's set and its WAV are untouched (shared, so kept)");
    // A second Save As of the same set adds no duplicate names.
    hook_save("/projects/song3.xy");
    g.blocks(300);
    EXPECT(fake::files[kFolder + "sets/.keep"].size() == 3 * ::looper::name_bytes, "004f: .keep holds each name once");
}

void autosave_fails() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    open_project(g, "/projects/song.xy");
    const std::string song = key_now();
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0), "004f: a loop in song");
    EXPECT(minus(g) == "saved 1 loop", "004f: saved");
    const std::vector<unsigned char> good = fake::files[set_of(song)];
    const std::string w0 = name_in(song, 0);
    EXPECT(record(g, 1, 1), "004f: a second loop, unsaved");
    fake::card_bytes = fake::used() + 1000;   // the card is full
    fake::popups.clear();
    open_project(g, "/projects/other.xy");
    const std::string said = load_answer(g);
    settle(g);
    EXPECT(saw("autosave failed: card full?") && said == "unsaved loops dropped", "004f: card full: the autosave says so, then the switch says the loops are gone");
    EXPECT(fake::files[set_of(song)] == good && fake::files.count(kFolder + w0), "004f: ...and song's saved set and WAV are exactly as they were");
    fake::card_bytes = 1u << 30;
    open_project(g, "/projects/song.xy");
    EXPECT(load_answer(g) == "loops loaded (1)", "004f: song opens with its saved loop");
    settle(g);
    // Room for the new WAV but not for the set: the set stays as it was, nothing removed.
    EXPECT(overdub(g, 0), "004f: loop changed");
    const std::vector<unsigned char> kept = fake::files[set_of(song)];
    const std::string old0 = name_in(song, 0);
    const u32 wavs_before = wav_count();
    fake::card_bytes = fake::used() + ::looper::bar_frames(1, 900) * 4 + 44 + 200;
    fake::popups.clear();
    open_project(g, "/projects/other.xy");
    load_answer(g);
    settle(g);
    fake::card_bytes = 1u << 30;
    EXPECT(saw("autosave failed: card full?") && fake::files[set_of(song)] == kept && fake::files.count(kFolder + old0) && wav_count() == wavs_before + 1,
           "004f: the WAV fits but the set can't be written: the autosave says so, the old set and its WAV stay");
}

void cleanup_keeps_latest() {
    card_with_projects();
    power_cycle();
    Gui g;
    hook_load(kWorkspace);
    g.blocks(300);
    // A 003b-style single save and a stray WAV beside the sets: never touched.
    fake::folders[kFolder.substr(0, kFolder.size() - 1)] = true;
    fake::files[kFolder + "loop-1-1bar-90bpm-001.wav"] = std::vector<unsigned char>(100, 1);
    fake::files[kFolder + "song-1-1bar-90bpm-009.wav"] = std::vector<unsigned char>(100, 2);
    open_project(g, "/projects/song.xy");
    const std::string song = key_now();
    g.play();
    g.blocks(200);
    EXPECT(record(g, 0, 0) && record(g, 1, 0), "004f: two loops");
    EXPECT(minus(g) == "saved 2 loops", "004f: saved");
    const std::string a0 = name_in(song, 0), a1 = name_in(song, 1);
    EXPECT(overdub(g, 0), "004f: loop 1 changed");
    fake::card_log.clear();
    EXPECT(minus(g) == "saved 2 loops", "004f: saved again");
    const std::string b0 = name_in(song, 0);
    EXPECT(b0 != a0 && !fake::files.count(kFolder + a0) && fake::files.count(kFolder + b0) && fake::files.count(kFolder + a1) &&
           X::looper::engine.removed() == 1, "004f: the replaced WAV of loop 1 is gone, the new one and loop 2's stay");
    const size_t renamed = log_at("rename " + set_of(song)), removed = log_at("remove " + kFolder + a0);
    EXPECT(renamed != ~size_t(0) && removed != ~size_t(0) && renamed < removed, "004f: removed only after the new set was renamed into place");
    EXPECT(fake::files.count(kFolder + "loop-1-1bar-90bpm-001.wav") && fake::files.count(kFolder + "song-1-1bar-90bpm-009.wav"),
           "004f: a 003b single save and a WAV no set named are left alone");
    // Unchanged save: nothing removed.
    EXPECT(minus(g) == "saved 2 loops" && X::looper::engine.removed() == 0, "004f: an unchanged save removes nothing");
    // The autosave cleans up the same way.
    EXPECT(overdub(g, 1), "004f: loop 2 changed");
    open_project(g, "/projects/other.xy");
    load_answer(g);
    settle(g);
    EXPECT(!fake::files.count(kFolder + a1) && fake::files.count(kFolder + name_in(song, 1)), "004f: the autosave replaced loop 2's WAV and removed the old one");
    // A loop that did not load (unreadable) is left out of the next save, and its file stays.
    open_project(g, "/projects/song.xy");
    load_answer(g);
    settle(g);
    const std::string c1 = name_in(song, 1);
    auto good = fake::files[kFolder + c1];
    fake::files[kFolder + c1][22] = 1;   // mono: refused on load
    open_project(g, "/projects/other.xy"); load_answer(g); settle(g);
    open_project(g, "/projects/song.xy");
    EXPECT(load_answer(g) == "loaded 1, 1 unreadable", "004f: loop 2 refused");
    settle(g);
    EXPECT(overdub(g, 0), "004f: loop 1 changed");
    EXPECT(minus(g) == "saved 1 loop" && fake::files.count(kFolder + c1), "004f: the save leaves loop 2 out and its WAV on the card");
}

void run_all() {
    partial_load_autosave();
    switch_saves_the_old_project();
    unnamed_and_new_projects();
    save_as_then_switch(false);
    save_as_then_switch(true);
    autosave_fails();
    cleanup_keeps_latest();
}
}
