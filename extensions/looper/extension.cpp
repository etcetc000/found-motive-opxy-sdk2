// Looper 004i (test): 004h with a clearer E2 popup (an empty loop: its length; a loop with audio: "next take"), and tests of the loaded-loops and stopped-sequencer cases.
// Looper 004h (test): 004g plus turns on the Looper screen (unshifted, through the
// SDK panel while the Looper draws): E1 selects loop 1-4
// (stops at the ends), E2 sets the selected loop's length (1/2 bar, 1, 2, 4, 8, 16:
// the next take; a recorded loop keeps its own), E3 its direction (right reverse,
// left forward; Slot::direction turns the frames round, click-free, bar-locked),
// E4 its level (the Aux 5 level row). Length row, level and direction ride in each
// loop's set entry (after its name, so the set stays version 1 and older sets load),
// and come back to the GUI's rows in .loaded. A turn with any encoder held is ignored.
// Looper 004g (test): 004f plus loop controls on the Looper screen. On an instrument
// track's engine page with the Looper drawing, E1-E4 are loops 1-4's own buttons
// (press: the Aux 5 button aimed at loop n, which it also selects; Shift + press:
// mute or unmute; held 2 s: clear a muted loop, else undo/redo), each with a popup.
// The GUI tick polls the click switches (looper_io::engine_page_keys) and sends one
// side frame per action (EngineKeys); the audio side's Engine::slot_command runs it.
// Looper 004f (test): 004e plus an autosave when another project opens (the loops
// changed since the last save go to the project being left, named by the set the
// looper last loaded or saved), and only the latest WAV of each loop kept after a
// save (sets/.keep lists the WAVs a Save As copy shares, which stay).
// Looper 004e (test): 004d plus loop sets. Metronome + minus saves every loop of the
// open project (WAVs and a small set file under /fat32/samples/user/looper), and when
// that project opens again, after a power cut too, the loops come back into their
// slots. The SDK's project hooks name the open project (project.hpp); the
// GUI asks through .request and the command bit, and the audio side's worker does the
// card work, as Sample Studio's does (Max Mockett, MIT). The sound path is unchanged.
// Looper 004d (test): 004c plus a second route for the Looper screen. The audio side
// also keeps a 64-byte state record in /fat32/samples/user/looper/.state (written in
// place by its worker on a change and every 3 s; the card is the route 003c's debug
// readout proved on the device), and the GUI side reads it twice a second into
// looper_mirror::gui(), which the screen draws from when no audio snapshot arrives.
// Nothing else changes in what the looper does.
// Looper 004c (test): 004a's audio side unchanged; on the GUI side a save whose
// worker job is lost is posted again instead of waiting for ever (see input_tick).
// Looper 004a (test): 003e plus a read-only state mirror for the Looper screen
// machine (publish_mirror). Looper 003e: a four-slot, Boss-style live looper on Aux 5 (SDK #424 live_input
// with the Found Motive button, transport, bank, pool and file patch), which saves
// a loop as a WAV. The release of 003d: the same code with its debug readout
// (kDebug) switched off. The GUI sends play, tempo and bar position to the audio
// side (side frames), since the audio board never sees stock's playing flag.
// Found Motive, private. Reference: kristapskristaps' Auto Tune live_input
// processor; loop memory from the sample pool, and card writes on the background
// worker, as Max Mockett's Sample Studio does them (MIT).
#include <opxy/extension/Extension.hpp>
#include <opxy/extension/LiveInput.hpp>
#include "mirror.hpp"
#include "engine.hpp"
#include "project.hpp"
#include "services.hpp"
#include "messages.hpp"

namespace opxy { namespace extensions { namespace looper {
namespace {
// A new press must travel with the rows it acts on. A timing message can
// otherwise deliver the press while the receiver still has the previous slot.
struct Sender {
    bool external, held, active, row_due;
    u32 published_switches;
    u32 presses, command_bit, payload, since, ticks, sent;
    void sample() {
        const bool down = external || looper_io::aux_button();
        if (down && !held) {
            presses = (presses + 1u) & 7u;
            row_due = true;
        }
        held = down;
    }
    void tick(u32 now) {
        sample();
        if (active && ticks >= 2 && now - since >= 8u) active = false;
        else if (active && ticks < 2) ++ticks;
    }
    void button(bool down) {
        external = down;
        sample();
        live_input::publishMessage();
    }
    u32 command() {
        command_bit ^= 1u;
        live_input::publishMessage();
        return command_bit;
    }
    bool side(u32 value) {
        if (active || row_due || value >= ::looper::messages::payload_limit) return false;
        active = true;
        payload = value;
        since = looper_io::now_ms();
        ticks = 1;
        ++sent;
        live_input::publishMessage();
        return true;
    }
    u32 flags() const { return ::looper::messages::switches(held, presses, command_bit); }
};
Sender sender{};
struct Pool {
    static void post(void (*job)(u32), u32 arg) { looper_io::post(job, arg); }
    static void* allocate(u32 bytes) { return worker::poolAllocate(bytes); }
    static void release(void* block) { worker::poolFree(block); }
    static u32 in_use() { return worker::poolInUse(); }
    static void barrier() { worker::barrier(); }
    static const u32 capacity = worker::kPoolCapacity, headroom = worker::kPoolHeadroom;
    typedef worker::File File;
    static File* file_open(const char* path, const char* mode) { return worker::fileOpen(path, mode); }
    static u32 file_write(const void* from, u32 size, u32 count, File* f) { return worker::fileWrite(from, size, count, f); }
    static u32 file_read(void* to, u32 size, u32 count, File* f) { return worker::fileRead(to, size, count, f); }
    static bool file_close(File* f) { return worker::fileClose(f); }
    static bool rename_file(const char* from, const char* to) { return worker::renameFile(from, to); }
    static void remove_file(const char* path) { worker::removeFile(path); }
    static bool file_exists(const char* path) { return worker::fileExists(path); }
};
::looper::Engine<Pool> engine;
u32 last_presses, last_command;
bool baseline, chord_held;
u32 chord_at;   // GUI ms when the Record chord went down (a lost release lets go after 3 s)
const u32 kChordMs = 3000;

constexpr const char* slot_choices[] = {"1", "2", "3", "4"};
constexpr const char* bar_choices[] = {"1/2", "1", "2", "4", "8", "16"};   // 004h: 1/2 bar first
constexpr const char* amounts[] = {"0%", "7%", "13%", "20%", "27%", "33%", "40%", "47%",
                                   "53%", "60%", "67%", "73%", "80%", "87%", "93%", "100%"};
constexpr const char* decays[] = {"100%", "98%", "95%", "90%", "85%", "80%", "70%", "50%"};
constexpr const char* after_take[] = {"play", "dub"};
constexpr const char* switches[] = {"off", "on"};
const u32 bar_counts[6] = {0, 1, 2, 4, 8, 16};   // 0: 1/2 bar
const u32 amount_q15[16] = {0, 2185, 4369, 6554, 8738, 10923, 13107, 15292,
                            17476, 19661, 21845, 24030, 26214, 28399, 30583, 32768};
const u32 decay_q15[8] = {32768, 32113, 31130, 29491, 27853, 26214, 22938, 16384};
enum Row : u32 { kSlot, kBars, kLevel, kDry, kDecay, kRecTo, kLimit };

// "loop 2: 4 bars", for the popup.
void caption(char* out, u32 slot, u32 bars_index) {
    const char* bars = bar_choices[bars_index < 6 ? bars_index : 2];
    u32 n = 0;
    for (const char* p = "loop "; *p; ++p) out[n++] = *p;
    out[n++] = static_cast<char>('1' + (slot & 3));
    out[n++] = ':';
    out[n++] = ' ';
    for (const char* p = bars; *p; ++p) out[n++] = *p;
    for (const char* p = bars_index <= 1 ? " bar" : " bars"; *p; ++p) out[n++] = *p;
    out[n] = 0;
}

// ---- Saving (GUI side, main board) ----
// Metronome + minus asks the audio side to save every loop as the open project's
// set (004e; 003b saved the selected loop). First a job on the main board's worker
// makes the folders, removes a stale answer and writes .request (the set's key),
// then the command bit flips; the audio side copies each loop, writes the WAVs and
// the set on its own worker and leaves its answer in .result-<bit>, which a job here
// reads every half second (as Sample Studio's editor waits for its print).
enum GuiSave : u32 { kIdle, kPreparing, kWaiting };
GuiSave gui_save;
u32 command_bit, save_started, last_poll, prepare_posted;
volatile bool prepared, polled, polling;
char answer[32];
volatile u32 answer_length;
const u32 kPollMs = 500, kGiveUpMs = 600000;   // 004e: up to four long loops, each copied and written
// 004c: a job the main board's worker never runs must not hold the save forever.
// prepare_job and poll_job do the same thing however often they run, so a lost
// one is posted again; a card that never answers the prepare gives up with a popup.
const u32 kRepostMs = 2000, kPrepareGiveUpMs = 12000, kHintMs = 10000;

// ---- 004e: requests to the audio side (.request), for a save or a load ----
namespace lp = ::opxy::looper_project;
const char kRequestTemporary[] = "/fat32/samples/user/looper/.request.tmp";
const char kCopyTemporary[] = "/fat32/samples/user/looper/sets/.copy.tmp";
char save_key[::looper::key_bytes], load_key[::looper::key_bytes], away_key[::looper::key_bytes];
u32 gui_seq;   // the newest request this GUI wrote
void make_folders() {
    worker::makeFolder("/fat32/samples/user");
    worker::makeFolder("/fat32/samples/user/looper");
    worker::makeFolder("/fat32/samples/user/looper/sets");
}
// Writes .request (one more than the newest on the card); its sequence, or 0.
u32 write_request(u32 op, const char* key, const char* away = "") {
    ::looper::Request r;
    u32 n = 0, seq = gui_seq;
    if (worker::File* f = worker::fileOpen(::looper::request_file, "rb")) { n = worker::fileRead(&r, 1, sizeof r, f); worker::fileClose(f); }
    if (n == sizeof r && r.magic == ::looper::request_magic && r.seq > seq) seq = r.seq;
    ++seq;
    if (!seq) seq = 1;
    for (u32 k = 0; k < sizeof r; ++k) reinterpret_cast<unsigned char*>(&r)[k] = 0;
    r.magic = ::looper::request_magic;
    r.seq = seq;
    r.op = op;
    ::looper::append(r.key, sizeof r.key, 0, key);
    ::looper::append(r.away, sizeof r.away, 0, away);
    ::looper::seal(r);
    worker::File* f = worker::fileOpen(kRequestTemporary, "wb");
    bool ok = f && worker::fileWrite(&r, 1, sizeof r, f) == sizeof r;
    if (f && !worker::fileClose(f)) ok = false;
    worker::removeFile(::looper::request_file);   // never a stale request left for the audio side
    ok = ok && worker::renameFile(kRequestTemporary, ::looper::request_file);
    if (!ok) { worker::removeFile(kRequestTemporary); return 0; }
    gui_seq = seq;
    return seq;
}
volatile u32 save_seq;
void prepare_job(u32 bit) {
    make_folders();
    char path[64];
    ::looper::result_path(path, sizeof path, bit);
    worker::removeFile(path);
    save_seq = write_request(::looper::kOpSave, save_key);
    worker::barrier();
    prepared = true;
}
void poll_job(u32 bit) {
    char path[64];
    ::looper::result_path(path, sizeof path, bit);
    u32 n = 0;
    if (worker::File* f = worker::fileOpen(path, "rb")) {
        n = worker::fileRead(answer, 1, sizeof answer - 1, f);
        worker::fileClose(f);
    }
    answer[n < sizeof answer ? n : sizeof answer - 1] = 0;
    answer_length = n;
    worker::barrier();
    polled = true;
}
// Loads: when another project opens (or this one again), its set replaces the loops.
enum GuiLoad : u32 { kLoadIdle, kLoadPreparing, kLoadWaiting };
GuiLoad gui_load;
volatile bool load_prepared, load_polled, load_polling, load_has_set;
volatile u32 load_seq, loaded_seq, loaded_stage;
char loaded_text[32], loaded_note[32];
unsigned char loaded_bank[4][2];   // 004h: the loops' length and level choices + 1 (0: none)
// 004f: a popup shown a moment after another (the load's answer after the autosave's).
char later_text[32];
u32 later_at;
bool progress_shown;
u32 load_posted, load_started, load_last_poll, load_flipped;
char gui_held_key[::looper::key_bytes];   // the set last loaded or saved (the audio side keeps its loops for it)
const u32 kReflipMs = 5000;
bool load_hinted;
void load_request_job(u32) {
    make_folders();
    char path[96];
    ::looper::set_path(path, sizeof path, load_key);
    load_has_set = load_key[0] && worker::fileExists(path);
    load_seq = write_request(::looper::kOpLoad, load_key, away_key);
    worker::barrier();
    load_prepared = true;
}
void load_poll_job(u32) {
    ::looper::Loaded a;
    u32 n = 0;
    if (worker::File* f = worker::fileOpen(::looper::loaded_file, "rb")) { n = worker::fileRead(&a, 1, sizeof a, f); worker::fileClose(f); }
    if (n == sizeof a && a.magic == ::looper::loaded_magic) {
        a.text[sizeof a.text - 1] = 0;
        a.note[sizeof a.note - 1] = 0;
        ::looper::append(loaded_text, sizeof loaded_text, 0, a.text);
        ::looper::append(loaded_note, sizeof loaded_note, 0, a.note);
        loaded_stage = a.stage;
        for (u32 i = 0; i < 4; ++i) { loaded_bank[i][0] = a.bank[i][0]; loaded_bank[i][1] = a.bank[i][1]; }
        loaded_seq = a.seq;
    } else loaded_seq = 0;
    worker::barrier();
    load_polled = true;
}
// 004f: adds a set's WAV names to sets/.keep (rewritten through a temporary file).
const char kKeepTemporary[] = "/fat32/samples/user/looper/sets/.keep.tmp";
bool keep_names(const ::looper::SetFile& set) {
    bool have[::looper::slots] = {};
    // First upgrade any legacy index without copying partial reads to the new file.
    if (!::looper::read_keep<Pool>([](const char*, u32, u32) { return true; })) return false;
    worker::File* out = worker::fileOpen(kKeepTemporary, "wb");
    if (!out) return false;
    u32 records = 0;
    char record[::looper::name_bytes];
    bool ok = ::looper::read_keep<Pool>([&](const char* name, u32, u32 pass) {
        if (pass) return false;
        for (u32 i = 0; i < set.count && i < ::looper::slots; ++i)
            if (lp::same(name, set.e[i].name)) have[i] = true;
        ++records;
        return worker::fileWrite(name, 1, sizeof record, out) == sizeof record;
    });
    for (u32 i = 0; ok && i < set.count && i < ::looper::slots; ++i) {
        if (have[i]) continue;
        if (records++ >= ::looper::keep_limit) { ok = false; break; }
        for (u32 k = 0; k < sizeof record; ++k) record[k] = 0;
        ::looper::append(record, sizeof record, 0, set.e[i].name);
        ok = worker::fileWrite(record, 1, sizeof record, out) == sizeof record;
    }
    if (ok) ok = worker::fileWrite(::looper::keep_end, 1, sizeof record, out) == sizeof record;
    if (!worker::fileClose(out)) ok = false;
    if (ok) ok = ::looper::replace_metadata<Pool>(kKeepTemporary, ::looper::keep_file);
    if (!ok) worker::removeFile(kKeepTemporary);
    return ok;
}
// A project saved under a new name (Save As, or the first name): its set comes along.
char copy_from[::looper::key_bytes], copy_to[::looper::key_bytes];
bool copy_pending, copy_failed, no_manifest;
volatile bool copy_done;
bool copy_ok, copy_allow_empty, copy_conflict;
u32 copy_posted, copy_ticket;
bool move_unnamed;
void copy_set_job(u32 ticket) {
    if (ticket != copy_ticket || copy_done) return;
    copy_ok = false;
    make_folders();
    char from[96], to[96];
    ::looper::set_path(from, sizeof from, copy_from);
    ::looper::set_path(to, sizeof to, copy_to);
    // A stock Save As cannot authorize overwriting a separate loop set.
    char backup[104];
    ::looper::append(backup, sizeof backup, ::looper::append(backup, sizeof backup, 0, to), ".bak");
    copy_conflict = worker::fileExists(to) || worker::fileExists(backup);
    if (copy_conflict) {
        worker::barrier();
        copy_done = true;
        return;
    }
    ::looper::SetFile set;
    u32 n = 0;
    bool empty = !copy_from[0];
    if (!empty && ::looper::recover_metadata<Pool>(from)) {
        if (worker::File* f = worker::fileOpen(from, "rb")) {
            n = worker::fileRead(&set, 1, sizeof set, f);
            if (!worker::fileClose(f)) n = 0;
        } else if (copy_allow_empty && !worker::fileExists(from)) {
            // The source and its backup have now been checked again on the card.
            empty = true;
        }
    }
    if (empty) {
        // Reserve the name with the same no-overwrite rename as a full set.
        set = {};
        set.magic = ::looper::set_magic;
        set.version = ::looper::set_version;
        ::looper::seal(set);
        n = sizeof set;
    }
    if (n == sizeof set && set.magic == ::looper::set_magic && set.version == ::looper::set_version &&
        set.count <= ::looper::slots && ::looper::sealed(set)) {
        worker::File* f = worker::fileOpen(kCopyTemporary, "wb");
        bool ok = f && worker::fileWrite(&set, 1, sizeof set, f) == sizeof set;
        if (f && !worker::fileClose(f)) ok = false;
        // Protect shared WAVs before publishing a second reference to them.
        if (ok && !move_unnamed && set.count) ok = keep_names(set);
        if (ok) ok = worker::renameFile(kCopyTemporary, to);
        if (!ok) worker::removeFile(kCopyTemporary);
        else {
            copy_ok = true;
            if (move_unnamed) worker::removeFile(from);
        }
    }
    worker::barrier();
    copy_done = true;
}
// After a set saved: the workspace's sidecar names it at once, so a power cut before
// stock's next workspace save still finds it (that save rewrites it, bound to the file).
char sidecar_key[::looper::key_bytes];
void sidecar_job(u32) {
    const auto& project = lp::shared();
    if (!project.workspace_bytes || project.renaming || !lp::same(project.key, sidecar_key)) return;
    lp::Sidecar r;
    for (u32 k = 0; k < sizeof r; ++k) reinterpret_cast<unsigned char*>(&r)[k] = 0;
    r.magic = lp::sidecar_magic;
    r.bytes = project.workspace_bytes;
    r.crc = project.workspace_crc;
    lp::copy(r.key, sidecar_key, lp::key_bytes);
    char path[lp::path_bytes];
    if (!lp::sidecar_path(lp::shared().workspace_path, path, sizeof path)) return;   // no workspace seen yet
    if (!lp::bind<Pool>(path, r)) lp::shared().binding_failed = true;
}
// A deserialized project can still be rejected. Only change the open set
// when stock activates the buffer. Do not keep a borrowed project path.
bool project_started, want_load;
u32 loads_seen, renames_seen, generation_seen, minted;
const u32 kSwapMs = 10000;
lp::Shared staged{};
u32 staged_token, staged_at;
bool staged_clock;
void activate(u32 token) {
    if (!token || staged_token != token) return;
    worker::barrier();
    auto& current = lp::shared();
    staged.loads = current.loads + 1;
    staged.renames = current.renames;
    current = staged;
    staged_token = 0;
}
void project_file(const ProjectFile& file) {
    if (!file.path || !lp::ends_xy(file.path)) return;
    if (file.saved) {
        activate(file.token);
        lp::saved<Pool>(lp::shared(), file.path, file.measured, file.bytes, file.crc);
        return;
    }
    staged_token = 0;
    staged_clock = false;
    staged = lp::Shared{};
    lp::loaded<Pool>(staged, file.path, file.measured, file.bytes, file.crc);
    worker::barrier();
    staged_token = file.token;
}
void project_tick(u32 now) {
    lp::Shared& p = lp::shared();
    const u32 generation = looper_io::project_generation();
    if (p.binding_failed) {
        p.binding_failed = false;
        looper_io::popup("loops: workspace write failed");
    }
    if (!project_started) {
        project_started = true;
        generation_seen = generation;
        loads_seen = 0;
        renames_seen = p.renames;
    }
    if (staged_token) {
        if (!staged_clock) { staged_at = now; staged_clock = true; }
        if (now - staged_at >= kSwapMs) staged_token = 0;
        else activate(activeProjectToken());
    }
    if (p.loads != loads_seen) {
        loads_seen = p.loads;
        if (p.detached) looper_io::popup("loops: check workspace");
        want_load = true;
    } else if (generation != generation_seen) {
        staged_token = 0;
        p.workspace_bytes = 0;
        p.temporary = false;
        p.key[0] = 0;
        p.renamed_from[0] = 0;
        p.renaming = false;
        want_load = true;
    }
    generation_seen = generation;
    if (copy_pending && copy_done) {
        worker::barrier();
        copy_pending = false;
        if (copy_ok) {
            no_manifest = false;
            lp::copy(gui_held_key, copy_to, sizeof gui_held_key);
            copy_failed = false;
            if (!want_load && lp::same(p.key, copy_to)) {
                p.renamed_from[0] = 0;
                p.renaming = false;
                if (p.workspace_bytes) {
                    lp::copy(sidecar_key, copy_to, sizeof sidecar_key);
                    looper_io::post(sidecar_job, 0);
                }
            }
        } else {
            looper_io::popup(copy_conflict ? "loops: use a new name" : "loops: Save As failed, retry");
            copy_failed = true;
            // Keep the source available for another named save. Do not rebind
            // a new project that opened while the worker was copying.
            if (!want_load && lp::same(p.key, copy_to)) {
                lp::copy(p.key, copy_from, sizeof p.key);
                p.temporary = move_unnamed;
                p.renamed_from[0] = 0;
                p.renaming = false;
            }
        }
    }
    if (copy_pending && now - copy_posted >= kRepostMs) {
        copy_posted = now;
        looper_io::post(copy_set_job, copy_ticket);
    }
    if (p.renames != renames_seen && !copy_pending && gui_save == kIdle && !want_load && gui_load == kLoadIdle) {
        renames_seen = p.renames;
        if (p.renaming && lp::valid_key(p.key)) {
            lp::copy(copy_from, p.renamed_from[0] && lp::valid_key(gui_held_key) ? gui_held_key : p.renamed_from, sizeof copy_from);
            lp::copy(copy_to, p.key, sizeof copy_to);
            copy_allow_empty = no_manifest && lp::same(copy_from, gui_held_key);
            if (lp::same(copy_from, copy_to)) {
                copy_failed = false;
                lp::copy(gui_held_key, copy_to, sizeof gui_held_key);
                p.renamed_from[0] = 0;
                p.renaming = false;
                return;
            }
            move_unnamed = p.move_on_rename && lp::same(copy_from, p.renamed_from);
            copy_pending = true;
            copy_done = false;
            copy_posted = now;
            ++copy_ticket;
            worker::barrier();
            looper_io::post(copy_set_job, copy_ticket);
        }
    }
}
// The key for a save: the open project's, or for a new unsaved one a fresh "new-..."
// that its first named save carries over (a rename) and the workspace remembers.
void mint_key(char* k) {
    u32 h = looper_io::now_ms() * 2654435761u ^ looper_io::project_generation() ^ (++minted * 40503u);
    u32 n = ::looper::append(k, lp::key_bytes, 0, "new-");
    for (u32 i = 0; i < 8; ++i, h <<= 4) {
        const u32 d = h >> 28;
        k[n++] = static_cast<char>(d < 10 ? '0' + d : 'a' + d - 10);
    }
    k[n] = 0;
}
void current_key(char* out) {
    lp::Shared& p = lp::shared();
    if (!lp::valid_key(p.key)) {
        char k[lp::key_bytes];
        mint_key(k);
        lp::copy(p.key, k, lp::key_bytes);
        p.temporary = true;
    }
    lp::copy(out, p.key, ::looper::key_bytes);
}
const u32 kLaterMs = 1500;
void load_tick(u32 now) {
    if (later_text[0] && static_cast<i32>(now - later_at) >= 0) {
        looper_io::popup(later_text);
        later_text[0] = 0;
    }
    if (want_load && !copy_pending && gui_save == kIdle && gui_load != kLoadPreparing) {
        want_load = false;
        lp::copy(load_key, lp::valid_key(lp::shared().key) ? lp::shared().key : "", sizeof load_key);
        // 004f: the project being left is the one whose set the looper last loaded or
        // saved (it follows a Save As); a project never saved gets a fresh "new-" key,
        // so an autosave of its loops still lands on the card.
        if (!copy_failed && lp::valid_key(gui_held_key)) lp::copy(away_key, gui_held_key, sizeof away_key);
        else mint_key(away_key);
        copy_failed = false;
        progress_shown = false;
        gui_load = kLoadPreparing;
        load_prepared = load_polled = load_polling = false;
        load_hinted = false;
        load_posted = load_started = now;
        looper_io::post(load_request_job, 0);
        return;
    }
    if (gui_load == kLoadPreparing) {
        if (!load_prepared) {
            if (now - load_posted >= kRepostMs) { load_posted = now; looper_io::post(load_request_job, 0); }
            return;
        }
        worker::barrier();
        load_prepared = false;
        if (!load_seq) {   // the card refused: try again shortly
            gui_load = kLoadIdle;
            want_load = true;
            return;
        }
        // The command bit tells the audio side to read the request.
        command_bit = sender.command();
        load_flipped = now;
        gui_load = kLoadWaiting;
        load_started = load_last_poll = now;
        return;
    }
    if (gui_load != kLoadWaiting) return;
    if (load_polling && !load_polled && now - load_last_poll >= kRepostMs) load_polling = false;   // a lost poll job
    if (load_polled) {
        worker::barrier();
        load_polled = load_polling = false;
        if (loaded_seq == load_seq && loaded_stage == 1) {   // 004f: progress from the audio side
            if (!progress_shown && loaded_text[0]) looper_io::popup(loaded_text);
            progress_shown = true;
        } else if (loaded_seq == load_seq) {
            // The autosave's outcome first, the load's a moment later.
            if (loaded_note[0]) {
                looper_io::popup(loaded_note);
                lp::copy(later_text, loaded_text, sizeof later_text);
                later_at = now + kLaterMs;
            } else if (loaded_text[0]) looper_io::popup(loaded_text);
            no_manifest = !load_has_set && loaded_stage == 2;
            lp::copy(gui_held_key, load_key, sizeof gui_held_key);
            // 004h: the rows (Aux 5 Shift and the engine page) take each loop's saved
            // length and level.
            for (u32 i = 0; i < 4; ++i) {
                if (loaded_bank[i][0]) live_input::set_banked(i, kBars, loaded_bank[i][0] - 1u);
                if (loaded_bank[i][1]) live_input::set_banked(i, kLevel, loaded_bank[i][1] - 1u);
            }
            gui_load = kLoadIdle;
            return;
        }
    }
    if (load_has_set && !load_hinted && now - load_started >= kHintMs && !lp::same(load_key, gui_held_key)) {
        load_hinted = true;
        looper_io::popup("loops load when Aux 5 is on");
    }
    // A flip the audio side missed (Aux 5 off: it takes the bit as it finds it when it
    // starts again) is repeated every 5 s; a load already done ignores a repeat.
    if (now - load_flipped >= kReflipMs) {
        load_flipped = now;
        command_bit = sender.command();
    }
    // Waits as long as it takes (the audio side runs only while Aux 5 does), more slowly after a minute.
    const u32 every = now - load_started < 60000 ? kPollMs : 3000;
    if (!load_polling && now - load_last_poll >= every) {
        load_polling = true;
        load_last_poll = now;
        looper_io::post(load_poll_job, 0);
    }
}

// ---- Debug (003c) ----
// The audio side keeps its last events in a ring; a job on its worker writes them
// to /fat32/samples/user/looper-debug/.dbg (made 1 KB by the GUI at start, then
// only overwritten in place). The GUI reads that file every second and shows each
// new line, and its own events, as popups 1.2 s apart. The audio side also beeps:
// high for a press it saw, middle when a take starts, low when a loop plays,
// three low ones for no memory. Lines start "a:" (audio side) or "g:" (GUI).
constexpr bool kDebug = false;   // 003e: release build, no popups from the readout, no beeps, no .dbg file (true: the 003d debug build)
const char kDebugFolder[] = "/fat32/samples/user/looper-debug";
const char kDebugFile[] = "/fat32/samples/user/looper-debug/.dbg";
const u32 kDebugBytes = 1024, kRing = 12, kLine = 32;
// Audio side.
char ring_text[kRing][kLine];
volatile u32 ring_seq[kRing];
u32 next_seq = 1;
volatile bool dbg_pending;
u32 dbg_posted, dbg_blocks, dbg_writes_failed;
char dbg_out[kDebugBytes];
void event(const char* a, u32 number = ~0u, const char* b = nullptr, u32 number2 = ~0u) {
    if (!kDebug) return;
    const u32 i = next_seq % kRing;
    ring_seq[i] = 0;
    worker::barrier();
    u32 n = ::looper::append(ring_text[i], kLine, 0, a);
    if (number != ~0u) n = ::looper::append_number(ring_text[i], kLine, n, number);
    if (b) n = ::looper::append(ring_text[i], kLine, n, b);
    if (number2 != ~0u) ::looper::append_number(ring_text[i], kLine, n, number2);
    worker::barrier();
    ring_seq[i] = next_seq++;
}
void dbg_job(u32) {
    // Lines "<seq> <text>", oldest first, then "end", padded with spaces to the file's size.
    u32 n = 0;
    for (u32 k = 0; k < kDebugBytes; ++k) dbg_out[k] = ' ';
    u32 lowest = ~0u;
    for (u32 i = 0; i < kRing; ++i) if (ring_seq[i] && ring_seq[i] < lowest) lowest = ring_seq[i];
    for (u32 q = lowest; lowest != ~0u && q < lowest + kRing; ++q) {
        const u32 i = q % kRing;
        if (ring_seq[i] != q) continue;
        worker::barrier();
        char line[kLine + 12];
        u32 m = ::looper::append_number(line, sizeof line, 0, q);
        m = ::looper::append(line, sizeof line, m, " ");
        m = ::looper::append(line, sizeof line, m, ring_text[i]);
        if (ring_seq[i] != q) continue;   // rewritten meanwhile
        for (u32 k = 0; k < m && n + 1 < kDebugBytes - 8; ++k) dbg_out[n++] = line[k] == '\n' ? ' ' : line[k];
        dbg_out[n++] = '\n';
    }
    const char* end = "end\n";
    for (u32 k = 0; end[k]; ++k) dbg_out[n++] = end[k];
    if (worker::File* f = worker::fileOpen(kDebugFile, "r+b")) {
        if (worker::fileWrite(dbg_out, 1, kDebugBytes, f) != kDebugBytes) ++dbg_writes_failed;
        worker::fileClose(f);
    } else ++dbg_writes_failed;
    worker::barrier();
    dbg_pending = false;
}
// The audio side's own tick count while playing, for when stock's tick word on
// this board does not move (003c): from the tempo, 96 ticks a quarter note.
struct OwnClock {
    bool was_playing, frozen;
    u32 last_ticks, still_blocks, ticks, remainder;
    opxy::Transport apply(opxy::Transport t) {
        if (!t.playing) { was_playing = frozen = false; return t; }
        if (!was_playing) { was_playing = true; frozen = false; last_ticks = ticks = t.ticks96; still_blocks = remainder = 0; }
        else if (t.ticks96 != last_ticks) { last_ticks = t.ticks96; still_blocks = 0; }
        else ++still_blocks;
        if (!frozen && still_blocks > 1400 && t.bpm_x10) {   // 2 s without a tick while playing
            frozen = true;
            event("a: ticks frozen, own clock");
        }
        // 64 frames at bpm_x10 tenths of BPM: bpm_x10 * 6144 / 26,460,000 ticks.
        remainder += t.bpm_x10 * 6144u;
        while (remainder >= 26460000u) { remainder -= 26460000u; ++ticks; }
        if (frozen) t.ticks96 = ticks;
        else ticks = t.ticks96;
        return t;
    }
};
OwnClock own_clock;

// ---- Transport from the GUI (003d) ----
// On the device the audio side never sees stock's playing flag (003c test), so
// the GUI sends its own transport as side frames in the live word: 15 bits, bit 0
// the kind (0 position, 1 tempo), bit 1 playing, bits 2-14 the value: the tick
// within the bar (0-383; 511 when the GUI's tick word does not move) or the
// tempo in tenths of BPM. Position on play, stop and every beat; both at least
// once a second. The audio side runs its own bar clock from play start at that
// tempo and pulls it to the GUI's position when one arrives.
const u32 kSideKind = 1u, kSidePlaying = 2u, kNoPosition = 511u, kTicksPerBar = 384u;
// 004g: a tempo-kind frame whose value has bit 12 set is a loop command from the
// Looper screen's engine page: bits 5-6 a sequence (so a repeat is new), bits 2-4
// the op (::looper::SlotOp), bits 0-1 the loop. No tempo reaches 409.6 BPM.
const u32 kCommandMark = 0x1000u;
struct GuiSender {
    bool playing, pos_pending, tempo_pending, waiting_start;
    u32 bpm, beat, ticks, ticks_moved_ms, pos_ms, tempo_ms, edge_ms, edge_ticks;
    void tick(u32 now) {
        u32 b = 0, t = 0;
        bool on = false;
        looper_io::gui_transport(b, on, t);
        if (t != ticks) { ticks = t; ticks_moved_ms = now; }
        if (on != playing) {
            playing = on;
            pos_pending = tempo_pending = true;
            waiting_start = on;   // wait for stock's tick word to restart (or 50 ms)
            edge_ms = now;
            edge_ticks = t;
        }
        if (waiting_start && (t != edge_ticks || now - edge_ms >= 50)) waiting_start = false;
        if (on && t / 96 != beat) { beat = t / 96; pos_pending = true; }
        if (b != bpm) { bpm = b; tempo_pending = true; }
        if (now - pos_ms >= 1000) pos_pending = true;
        if (now - tempo_ms >= 1000) tempo_pending = true;
        const u32 flag = on ? kSidePlaying : 0;
        if (pos_pending && !waiting_start) {
            const bool moving = !on || now - ticks_moved_ms < 1000;
            const u32 value = moving ? t % kTicksPerBar : kNoPosition;
            if (sender.side(flag | value << 2)) { pos_pending = false; pos_ms = now; }
        } else if (tempo_pending && bpm < kCommandMark) {   // 004g: values from 4096 are loop commands
            if (sender.side(kSideKind | flag | bpm << 2)) { tempo_pending = false; tempo_ms = now; }
        }
    }
};
GuiSender gui_sender;

// ---- 004g: the Looper screen's engine page (GUI side) ----
// Stock passes an engine-page encoder click to the synth only to cycle alternates
// (the Looper has none), and has no hold, so the GUI tick watches the encoders'
// click switches itself, while the Looper screen is drawing (its frame count moves)
// and the page is an instrument track's engine page. Press En: loop n's button (and
// loop n selected); Shift + press En: mute or unmute loop n; held 2 s: the hold
// (clear a muted loop, else undo/redo). Each sends one command frame, queued.
const u32 kEngineHoldMs = 2000, kScreenFreshMs = 500, kMirrorFreshMs = 1500, kDoubleMs = 390;
// 004h: turns there (unshifted, while the Looper screen shows): E1 the selected loop,
// E2 its length, E3 its direction, E4 its level. A turn while any encoder is held
// down is ignored (and that encoder's hold no longer fires), so turns never press.
struct EngineKeys {
    u32 screen, screen_ms, mirror0, mirror_ms, down_at[4], press_at[4], queue[8], head, tail, seq;
    bool pressed_once[4];
    bool on, down[4], shifted[4], held_sent[4], muted_at_down[4];
    bool page_live, turned[4], rev_sent[4];
    i32 pending[4];
    // Called by stock's turn handling (GUI): takes the turn while the Looper screen shows.
    bool take(u32 position, i32 steps) {
        if (!page_live || position > 3) return false;
        bool held = false;
        for (u32 n = 0; n < 4; ++n) if (down[n]) { held = true; turned[n] = true; }
        if (held || !steps) return true;
        if (position < 3) steps = steps > 0 ? 1 : -1;   // lists: one step a detent group
        pending[position] += steps;
        return true;
    }
    void turns(u32 now) {
        for (u32 e = 0; e < 4; ++e) {
            const i32 steps = pending[e];
            if (!steps) continue;
            pending[e] = 0;
            char text[32];
            if (e == 0) {
                const u32 n = live_input::step_row(0, steps > 0 ? 1 : -1);   // clamps at loops 1 and 4
                cue(n & 3u, "");
                continue;
            }
            const u32 n = live_input::choice(kSlot) & 3u;
            const u32 w = slot_word(n, now);
            if (e == 1) {
                const u32 b = live_input::step_row(kBars, steps);
                // An empty loop takes the length now: "loop 1: 2 bars". A loop with audio (or
                // a take under way) keeps its own: the choice is for the next take, said plainly.
                const bool fresh = w == 0xffffffffu || (w & 3u) == ::opxy::looper_mirror::kEmpty;
                if (fresh) caption(text, n, b);
                else {
                    u32 k = ::looper::append(text, sizeof text, 0, "loop ");
                    k = ::looper::append_number(text, sizeof text, k, n + 1);
                    k = ::looper::append(text, sizeof text, k, " next take ");
                    k = ::looper::append(text, sizeof text, k, bar_choices[b < 6 ? b : 2]);
                    ::looper::append(text, sizeof text, k, b <= 1 ? " bar" : " bars");
                }
                looper_io::popup(text);
            } else if (e == 2) {
                const bool rev = steps > 0;   // right: reverse, left: forward
                const bool now_rev = w != 0xffffffffu ? (w & ::opxy::looper_mirror::kReverse) != 0 : rev_sent[n];
                if (rev != now_rev || rev != rev_sent[n]) send(rev ? ::looper::kSlotRev : ::looper::kSlotFwd, n);
                rev_sent[n] = rev;
                cue(n, rev ? "reverse" : "forward");
            } else {
                const u32 l = live_input::step_row(kLevel, steps);
                u32 k = ::looper::append(text, sizeof text, 0, "vol ");
                for (const char* a = amounts[l & 15u]; *a && *a != '%'; ++a) text[k++] = *a;   // as Aux 5 shows it
                text[k] = 0;
                cue(n, text);
            }
        }
    }
    bool shown(u32 now) {
        const auto* view = ::opxy::looper_mirror::screen();
        if (!view) return false;
        const u32 count = view[0];
        if (count != screen) { screen = count; screen_ms = now; on = true; }
        return on && now - screen_ms < kScreenFreshMs;
    }
    // Loop n's word as the Looper screen last drew it (either link), else from
    // looper_mirror::gui() while fresh, else 0xffffffff (the popup then names the loop only).
    u32 slot_word(u32 n, u32 now) {
        volatile u32* sc = ::opxy::looper_mirror::screen();
        if (sc && sc[1]) return sc[2 + 2 + 3 * n];
        volatile u32* g = ::opxy::looper_mirror::gui();
        if (!g) return 0xffffffffu;
        if (g[0] != mirror0) { mirror0 = g[0]; mirror_ms = now; }
        if (!mirror_ms || now - mirror_ms > kMirrorFreshMs) return 0xffffffffu;
        return g[2 + 3 * n];
    }
    static bool playing_now() {
        volatile u32* sc = ::opxy::looper_mirror::screen();
        const auto* g = ::opxy::looper_mirror::gui();
        return ((sc && sc[1] ? sc[3] : g ? g[1] : 0u) & 1u) != 0;
    }
    void send(u32 op, u32 n) {
        if (((tail + 1) & 7u) == head) return;   // full: eight unsent is far past any real hand
        queue[tail] = op << 2 | n;
        tail = (tail + 1) & 7u;
    }
    static void cue(u32 n, const char* what) {
        char text[32];
        u32 k = ::looper::append(text, sizeof text, 0, "loop ");
        k = ::looper::append_number(text, sizeof text, k, n + 1);
        if (*what) { k = ::looper::append(text, sizeof text, k, " "); ::looper::append(text, sizeof text, k, what); }
        looper_io::popup(text);
    }
    // What a press does, from the loop's last state (as Slot::press decides).
    static const char* press_cue(u32 w, bool playing) {
        if (w == 0xffffffffu) return "";
        const u32 state = w & 3u, mode = (w >> 2) & 3u;
        if (state == ::opxy::looper_mirror::kEmpty)
            return (w & ::opxy::looper_mirror::kUnloaded) ? "replace saved loop" : "rec";
        if (state == ::opxy::looper_mirror::kArmed) return "cancel";
        if (state == ::opxy::looper_mirror::kRec) return "";
        if (!(w & 16u)) return "play";
        if (!playing) return "muted";   // stopped: the press chooses whether it plays on start
        return mode == ::opxy::looper_mirror::kDub ? "play" : "overdub";
    }
    void tick(u32 now) {
        const bool page = shown(now);
        const u32 keys = page ? looper_io::engine_page_keys() : 0;
        const bool live = (keys >> 31) != 0;
        page_live = live;
        if (!live) for (u32 e = 0; e < 4; ++e) pending[e] = 0;
        for (u32 n = 0; n < 4; ++n) {
            const bool is_down = live && (keys & (1u << n));
            if (is_down && !down[n]) {
                down[n] = true;
                down_at[n] = now;
                held_sent[n] = false;
                turned[n] = false;
                shifted[n] = (keys & 16u) != 0;
                const u32 w = slot_word(n, now);
                const bool known = w != 0xffffffffu, loop = known && (w & 3u) == ::opxy::looper_mirror::kLoop;
                muted_at_down[n] = loop && !(w & 16u);
                if (shifted[n]) {
                    pressed_once[n] = false;
                    send(::looper::kSlotMute, n);
                    if (!known) cue(n, "mute");
                    else if (loop) cue(n, (w & 16u) ? "muted" : "unmuted");
                    else cue(n, (w & 3u) == ::opxy::looper_mirror::kEmpty ? "empty" : "busy");
                } else {
                    send(::looper::kSlotDown, n);
                    const u32 sel = live_input::choice(kSlot) & 3u;
                    if (sel != n) live_input::step_row(0, static_cast<i32>(n) - static_cast<i32>(sel));
                    // A second press within the double-press window: the audio side mutes
                    // a loop or drops an armed or recording one (as the Aux 5 double click).
                    const bool twice = pressed_once[n] && now - press_at[n] <= kDoubleMs && !muted_at_down[n];
                    pressed_once[n] = !twice && !muted_at_down[n];
                    press_at[n] = now;
                    if (twice) cue(n, !known ? "" : loop ? "muted" : (w & 3u) == ::opxy::looper_mirror::kEmpty ? "" : "cleared");
                    else if (!muted_at_down[n]) cue(n, press_cue(w, playing_now()));
                }
            } else if (down[n] && !shifted[n] && !held_sent[n] && !turned[n] && is_down && now - down_at[n] >= kEngineHoldMs) {
                held_sent[n] = true;
                send(::looper::kSlotHold, n);
                const u32 w = slot_word(n, now);
                if (muted_at_down[n]) cue(n, "cleared");
                else if (w != 0xffffffffu && (w & 3u) == ::opxy::looper_mirror::kLoop) {
                    cue(n, (w & ::opxy::looper_mirror::kNoUndo) ? "no undo" : "undo/redo");
                }
            } else if (!is_down && down[n]) {
                down[n] = false;
                if (!shifted[n] && !held_sent[n]) {
                    send(::looper::kSlotUp, n);
                    if (muted_at_down[n]) cue(n, "play");
                }
            }
        }
        turns(now);
        if (head != tail) {
            const u32 value = kCommandMark | (seq & 3u) << 5 | queue[head];
            if (sender.side(kSideKind | value << 2)) { head = (head + 1) & 7u; ++seq; }
        }
    }
};
EngineKeys engine_keys;
bool on_engine_turn(u32 track, u32 position, i32 steps) { (void)track; return engine_keys.take(position, steps); }

struct GuiClock {
    bool seen, playing, warned_position, started_now;
    u32 bpm_x10, ticks, remainder, debt;
    // A side frame (Parameters::side). Repeats of one frame do nothing new.
    void frame(u32 side, u32 audio_bpm) {
        if (!(side >> 31)) return;
        if ((side & kSideKind) && ((side >> 2) & 0x1fffu) >= kCommandMark) return;   // 004g: a loop command
        if (!seen) { seen = true; event("a: gui transport on"); }
        const bool on = (side & kSidePlaying) != 0;
        const u32 value = (side >> 2) & 0x1fffu;
        if (side & kSideKind) {
            if (value >= 200 && value <= 3000) bpm_x10 = value;
        }
        if (on && !playing) {
            playing = started_now = true;
            const bool position = !(side & kSideKind) && value < kTicksPerBar;
            // Just after the start: from the bar line, so the first bar counts.
            ticks = position && value >= 24 ? value : 0;
            remainder = debt = 0;
            char text[kLine];
            const u32 bpm = tempo(audio_bpm);
            u32 n = ::looper::append(text, kLine, 0, "a: play ");
            n = ::looper::append_number(text, kLine, n, bpm / 10);
            n = ::looper::append(text, kLine, n, ".");
            n = ::looper::append_number(text, kLine, n, bpm % 10);
            ::looper::append(text, kLine, n, bpm ? " bpm (from gui)" : " bpm (no tempo!)");
            event(text);
            return;
        }
        if (!on && playing) { playing = false; event("a: stop (from gui)"); return; }
        if (!playing || (side & kSideKind)) return;
        if (value == kNoPosition) {
            if (!warned_position) { warned_position = true; event("a: gui ticks frozen, own clock"); }
            return;
        }
        if (value >= kTicksPerBar) return;
        const u32 phase = ticks % kTicksPerBar;
        i32 d = static_cast<i32>(value) - static_cast<i32>(phase);
        if (d >= 192) d -= 384;
        if (d < -192) d += 384;
        if (d > 6) {
            // Ahead: jump, but never past a bar line (land on it, so it is a downbeat).
            const u32 to_bar = kTicksPerBar - phase;
            ticks += static_cast<u32>(d) < to_bar ? static_cast<u32>(d) : to_bar;
            debt = 0;
        } else if (d < -6) debt = static_cast<u32>(-d);   // behind the clock: hold back
    }
    u32 tempo(u32 audio_bpm) const { return bpm_x10 ? bpm_x10 : audio_bpm; }
    // This block's transport, then the clock moves on one block.
    opxy::Transport block(u32 audio_bpm) {
        const opxy::Transport t = {tempo(audio_bpm), ticks, playing};
        started_now = false;
        if (playing) {
            remainder += t.bpm_x10 * 6144u;
            u32 n = 0;
            while (remainder >= 26460000u) { remainder -= 26460000u; ++n; }
            const u32 held = debt < n ? debt : n;
            debt -= held;
            ticks += n - held;
        }
        return t;
    }
};
GuiClock gui_clock;
bool audio_transport_valid;
// The GUI's transport once it has sent one; before that stock's own on this
// board, if it ever reports playing (with the 003c own clock for frozen ticks).
opxy::Transport transport_of(const ::looper::messages::Input& p) {
    gui_clock.frame(p.side, p.transport.bpm_x10);
    if (p.transport.playing) audio_transport_valid = true;
    if (gui_clock.seen) return gui_clock.block(p.transport.bpm_x10);
    return own_clock.apply(p.transport);
}
// What the audio side last reported, to log changes.
u32 seen_state[4], seen_jobs, seen_ok, seen_fail, seen_bpm, input_peak, resets, presses_seen;
bool seen_playing, started_log, armed_before;
// Beeps: frames left, half period in frames, then queued repeats.
u32 tone_left, tone_half, tone_phase, tone_repeats, tone_gap;
void beep(u32 hz, u32 ms, u32 repeats = 0) {
    if (!kDebug) return;
    tone_half = 22050u / hz;
    tone_left = 44100u / 1000u * ms;
    tone_phase = 0;
    tone_repeats = repeats;
    tone_gap = 0;
}
void tones(i32* stereo) {
    const i32 level = 1 << 19;   // -12 dB of the Aux input's full scale (2^22)
    for (u32 f = 0; f < 64; ++f) {
        if (tone_gap) { if (!--tone_gap && tone_repeats) { --tone_repeats; tone_left = 3528; } continue; }
        if (!tone_left) continue;
        const i32 v = (tone_phase / tone_half) & 1u ? -level : level;
        ++tone_phase;
        stereo[2 * f] += v;
        stereo[2 * f + 1] += v;
        if (!--tone_left && tone_repeats) tone_gap = 3528;
    }
}
// The slot's state as a number: 0 empty, 1 armed, 2 recording, 3 playing, 4 overdub, 5 muted.
u32 state_code(const ::looper::Slot& s) {
    switch (s.state()) {
    case ::looper::Slot::kEmpty: return 0;
    case ::looper::Slot::kArmed: return 1;
    case ::looper::Slot::kRecording: return 2;
    default: return s.mode() == ::looper::Slot::kPlay ? 3 : s.mode() == ::looper::Slot::kDub ? 4 : 5;
    }
}
const char* const state_names[6] = {" empty", " armed", " recording", " playing", " overdub", " muted"};
// Rough dBFS of a 16-bit peak: -6 dB a bit below the top.
u32 minus_db(u32 peak) {
    u32 bits = 0;
    while (peak >> bits && bits < 16) ++bits;
    return bits >= 15 ? 0 : (15 - bits) * 6;
}
void debug_audio(const ::looper::messages::Input&, const opxy::Transport& t, u32 presses) {
    if (!kDebug) return;
    ++dbg_blocks;
    if (!started_log) { started_log = true; event("a: running"); }
    if (presses) { presses_seen += presses; event("a: got press ", presses_seen); beep(2000, 40); }
    for (u32 i = 0; i < 4; ++i) {
        const u32 code = state_code(engine.slot(i));
        if (code == seen_state[i]) continue;
        event("a: L", i + 1, state_names[code]);
        if (code == 2) beep(1000, 120);
        if (code == 3 && seen_state[i] == 2) beep(500, 120);
        seen_state[i] = code;
    }
    if (engine.dbg_alloc_ok() != seen_ok) {
        seen_ok = engine.dbg_alloc_ok();
        event("a: mem ok ", engine.dbg_alloc_bytes() >> 10, "KB");
    }
    if (engine.dbg_alloc_fail() != seen_fail) {
        seen_fail = engine.dbg_alloc_fail();
        event("a: mem FAIL ", engine.dbg_alloc_bytes() >> 10, "KB free ", engine.dbg_budget() >> 10);
        beep(250, 80, 2);
    }
    if (engine.dbg_jobs() && !seen_jobs) event("a: worker job ran");
    seen_jobs = engine.dbg_jobs();
    if (!gui_clock.seen && (t.playing != seen_playing || (t.playing && t.bpm_x10 != seen_bpm))) {
        if (t.playing) {
            char text[kLine];
            u32 n = ::looper::append(text, kLine, 0, "a: play ");
            n = ::looper::append_number(text, kLine, n, t.bpm_x10 / 10);
            n = ::looper::append(text, kLine, n, ".");
            n = ::looper::append_number(text, kLine, n, t.bpm_x10 % 10);
            ::looper::append(text, kLine, n, t.bpm_x10 ? " bpm" : " bpm (no tempo!)");
            event(text);
        } else event("a: stop");
        seen_playing = t.playing;
        seen_bpm = t.bpm_x10;
    }
    if (engine.downbeat()) {
        bool armed = armed_before;   // armed going into this block (a take may start on this line)
        for (u32 i = 0; i < 4; ++i) armed = armed || engine.slot(i).state() == ::looper::Slot::kArmed;
        if (armed) event("a: bar line ", engine.bar_count() + 1, " (armed)");
    }
    if (dbg_blocks % 2100 == 0) {   // every ~3 s: input level, bar, worker runs, resets
        char text[kLine];
        u32 n = ::looper::append(text, kLine, 0, "a: in -");
        n = ::looper::append_number(text, kLine, n, minus_db(input_peak));
        n = ::looper::append(text, kLine, n, "dB bar");
        n = ::looper::append_number(text, kLine, n, t.playing ? engine.bar_count() + 1 : 0);
        n = ::looper::append(text, kLine, n, " j");
        n = ::looper::append_number(text, kLine, n, engine.dbg_jobs());
        n = ::looper::append(text, kLine, n, " r");
        ::looper::append_number(text, kLine, n, resets);
        event(text);
        input_peak = 0;
    }
    if (!dbg_pending ? dbg_blocks - dbg_posted >= 700 : dbg_blocks - dbg_posted >= 7000) {
        dbg_pending = true;
        dbg_posted = dbg_blocks;
        worker::barrier();
        looper_io::post(dbg_job, 0);
    }
}
// GUI side: popups queued 1.2 s apart.
char shown[16][kLine];
u32 shown_head, shown_tail, last_shown, last_read, gui_seen_seq, gui_last_presses, gui_bpm, gui_started_ms, gui_last_warn;
bool gui_playing, gui_debug_ready, gui_debug_made, gui_first_tick;
u32 gui_edge_ticks;
volatile bool gui_reading, gui_read_done, gui_made;
char gui_buffer[kDebugBytes + 1];
volatile u32 gui_buffer_length;
void show(const char* text) {
    if (!kDebug) return;
    if (shown_tail - shown_head >= 16) ++shown_head;   // drop the oldest
    char* line = shown[shown_tail % 16];
    ::looper::append(line, kLine, 0, text);
    ++shown_tail;
}
void make_debug_job(u32) {
    worker::makeFolder("/fat32/samples/user");
    worker::makeFolder(kDebugFolder);
    if (worker::File* f = worker::fileOpen(kDebugFile, "wb")) {
        for (u32 k = 0; k < kDebugBytes; ++k) gui_buffer[k] = ' ';
        const char* end = "end\n";
        for (u32 k = 0; end[k]; ++k) gui_buffer[k] = end[k];
        worker::fileWrite(gui_buffer, 1, kDebugBytes, f);
        worker::fileClose(f);
    }
    worker::barrier();
    gui_made = true;
}
void read_debug_job(u32) {
    u32 n = 0;
    if (worker::File* f = worker::fileOpen(kDebugFile, "rb")) {
        n = worker::fileRead(gui_buffer, 1, kDebugBytes, f);
        worker::fileClose(f);
    }
    gui_buffer[n] = 0;
    gui_buffer_length = n;
    worker::barrier();
    gui_read_done = true;
}
void take_debug_lines() {
    // "<seq> <text>" lines up to "end"; each seq newer than the last shown is shown.
    const char* p = gui_buffer;
    while (*p) {
        u32 seq = 0;
        bool digits = false;
        while (*p >= '0' && *p <= '9') { seq = seq * 10 + static_cast<u32>(*p++ - '0'); digits = true; }
        if (!digits) break;
        if (*p == ' ') ++p;
        char text[kLine];
        u32 n = 0;
        while (*p && *p != '\n') { if (n + 1 < kLine) text[n++] = *p; ++p; }
        text[n] = 0;
        if (*p != '\n') break;   // a line cut short
        ++p;
        if (seq < gui_seen_seq && gui_seen_seq - seq > 1000) gui_seen_seq = 0;   // the audio side restarted
        if (seq > gui_seen_seq) { gui_seen_seq = seq; show(text); gui_debug_ready = true; }
    }
}
void gui_append_bpm(char* text, u32& n, u32 bpm_x10) {
    n = ::looper::append_number(text, kLine, n, bpm_x10 / 10);
    n = ::looper::append(text, kLine, n, ".");
    n = ::looper::append_number(text, kLine, n, bpm_x10 % 10);
    n = ::looper::append(text, kLine, n, " bpm");
}
void debug_gui(u32 now) {
    if (!kDebug) return;
    if (!gui_debug_made) {
        gui_debug_made = true;
        gui_started_ms = gui_last_warn = now;
        show("g: looper 003d debug on");
        looper_io::post(make_debug_job, 0);
    }
    // What the GUI sends: the press count in the live word.
    const u32 word = sender.flags() << 6;
    const u32 presses = (word >> 25) & 7u;
    if (presses != gui_last_presses) {
        gui_last_presses = presses;
        show((word >> 24) & 1u ? "g: sent press (held)" : "g: sent press");
    }
    u32 bpm = 0;
    bool playing = false;
    u32 gui_ticks = 0;
    looper_io::gui_transport(bpm, playing, gui_ticks);
    if (playing && !gui_playing) { gui_first_tick = true; gui_edge_ticks = gui_ticks; }
    if (gui_first_tick && playing && gui_ticks != gui_edge_ticks) {   // where stock's tick word starts (003d)
        gui_first_tick = false;
        char text[kLine];
        u32 n = ::looper::append(text, kLine, 0, "g: first tick ");
        n = ::looper::append_number(text, kLine, n, gui_ticks);
        n = ::looper::append(text, kLine, n, " from ");
        ::looper::append_number(text, kLine, n, gui_edge_ticks);
        show(text);
    }
    if (playing != gui_playing || (playing && bpm != gui_bpm)) {
        char text[kLine];
        u32 n = ::looper::append(text, kLine, 0, playing ? "g: play " : "g: stop");
        if (playing) gui_append_bpm(text, n, bpm);
        show(text);
        gui_playing = playing;
        gui_bpm = bpm;
    }
    if (gui_read_done) {
        worker::barrier();
        gui_read_done = gui_reading = false;
        take_debug_lines();
    }
    if (gui_made && !gui_reading && now - last_read >= 1000) {
        gui_reading = true;
        last_read = now;
        looper_io::post(read_debug_job, 0);
    }
    if (!gui_debug_ready && now - gui_last_warn >= 15000) {
        gui_last_warn = now;
        show("g: no news from audio side");
    }
    if (shown_tail != shown_head && now - last_shown >= 1200) {
        last_shown = now;
        looper_io::popup(shown[shown_head % 16]);
        ++shown_head;
    }
}

void queued_control(const Context&, const Control& control, const Actions& actions) {
    // Metronome + Record is the selected slot's button, from any track (the
    // claimed chord bypasses stock). Metronome + plus picks the next slot (4 wraps
    // to 1); Metronome + minus saves the selected one.
    if (control.key == keys::record && !control.pressed && chord_held) {
        chord_held = false;
        sender.button(false);
        return;
    }
    if (control.modifier != keys::metronome || !control.accepted) return;
    if (control.key == keys::record && control.pressed) {
        chord_held = true;
        chord_at = looper_io::now_ms();
        sender.button(true);
        show("g: rec chord down");
        return;
    }
    if (!control.pressed) return;
    char text[32];
    if (control.key == keys::plus) {
        const u32 now = live_input::choice(kSlot);
        const u32 slot = live_input::step_row(0, now >= 3 ? -3 : 1);
        caption(text, slot, live_input::choice(kBars));
        if (actions.notify) actions.notify(text);
        return;
    }
    if (control.key != keys::minus) return;
    if (copy_pending || copy_failed || lp::shared().renames != renames_seen) {
        if (actions.notify) actions.notify(copy_failed ? "loops: retry Save As" : "copying loops, wait");
        return;
    }
    if (staged_token || gui_load != kLoadIdle || want_load) {   // 004e: the project's loops come first
        const bool long_wait = gui_load == kLoadWaiting && looper_io::now_ms() - load_started >= kHintMs;
        if (actions.notify) actions.notify(long_wait ? "loading loops: is Aux 5 on?" : "loading loops, wait");
        return;
    }
    if (gui_save != kIdle) {
        // 004c: after 10 s with no answer, a hint (the audio side saves only while Aux 5 runs).
        const bool long_wait = gui_save == kWaiting && looper_io::now_ms() - save_started >= kHintMs;
        if (actions.notify) actions.notify(long_wait ? "still saving: is Aux 5 on?" : "still saving, wait");
        return;
    }
    current_key(save_key);
    if (actions.notify) actions.notify("saving loops");
    gui_save = kPreparing;
    prepared = false;
    save_started = prepare_posted = looper_io::now_ms();
    looper_io::post(prepare_job, command_bit ^ 1u);
}
// ---- 004d: the card route to the Looper screen ----
// Record (16 words, little endian on both boards): magic, sequence, the audio
// side's head word, the four slot words, the looper's block count, a check word.
const char kCardFile[] = "/fat32/samples/user/looper/.state";
const u32 kCardWords = 16, kCardMagic = 0x4c504346u, kCardCheck = 0xa5a5a5a5u;
inline u32 card_check(const u32* r) {
    u32 sum = kCardCheck;
    for (u32 i = 0; i < 8; ++i) sum = (sum << 5 | sum >> 27) ^ r[i];
    return sum;
}
// Audio side.
u32 card_out[kCardWords], card_last[5];
volatile bool card_pending;
u32 card_blocks, card_posted, card_written, card_seq;
void card_job(u32) {
    if (worker::File* f = worker::fileOpen(kCardFile, "r+b")) {
        worker::fileWrite(card_out, 1, 4 * kCardWords, f);
        worker::fileClose(f);
    }
    worker::barrier();
    card_pending = false;
}
// After each block: post a write when a slot word or the head's play and slot bits
// change (at most every 70 blocks), and every 2100 blocks (about 3 s) anyway.
void publish_card() {
    namespace m = ::opxy::looper_mirror;
    const volatile u32* w = m::mirror();
    if (!w) return;
    ++card_blocks;
    if (card_pending) {
        if (card_blocks - card_posted < 7000u) return;
        card_pending = false;   // a lost job: post again
    }
    bool changed = (w[1] & 7u) != card_last[0];
    for (u32 i = 0; i < 4; ++i) changed = changed || w[2 + 3 * i] != card_last[1 + i];
    const u32 since = card_blocks - card_written;
    if (!(changed && since >= 70u) && since < 2100u) return;
    card_last[0] = w[1] & 7u;
    for (u32 i = 0; i < 4; ++i) card_last[1 + i] = w[2 + 3 * i];
    card_out[0] = kCardMagic;
    card_out[1] = ++card_seq;
    card_out[2] = w[1];
    for (u32 i = 0; i < 4; ++i) card_out[3 + i] = w[2 + 3 * i];
    card_out[7] = w[0];
    card_out[8] = card_check(card_out);
    for (u32 i = 9; i < kCardWords; ++i) card_out[i] = 0;
    card_written = card_posted = card_blocks;
    card_pending = true;
    worker::barrier();
    looper_io::post(card_job, 0);
}
// GUI side.
u32 card_in[kCardWords];
volatile bool card_made, card_reading, card_read_done;
volatile u32 card_read_bytes;
bool card_make_posted, gui_was_playing;
u32 card_make_ms, card_read_ms, card_seen_seq, card_fresh_ms, card_hits, card_ticks, gui_bar, gui_within;
u32 card_words_in[5];   // head and the four slot words of the last good record
void make_card_job(u32) {
    worker::makeFolder("/fat32/samples/user");
    worker::makeFolder("/fat32/samples/user/looper");
    if (!worker::fileExists(kCardFile))
        if (worker::File* f = worker::fileOpen(kCardFile, "wb")) {
            u32 zero[kCardWords] = {};
            worker::fileWrite(zero, 1, 4 * kCardWords, f);
            worker::fileClose(f);
        }
    const bool made = worker::fileExists(kCardFile);   // no card or folder: tried again in 5 s
    worker::barrier();
    card_made = made;
}
void read_card_job(u32) {
    u32 n = 0;
    if (worker::File* f = worker::fileOpen(kCardFile, "rb")) {
        n = worker::fileRead(card_in, 1, 4 * kCardWords, f);
        worker::fileClose(f);
    }
    card_read_bytes = n;
    worker::barrier();
    card_read_done = true;
}
// Every GUI tick: keep the reads going and rebuild looper_mirror::gui().
void card_gui(u32 now) {
    namespace m = ::opxy::looper_mirror;
    ++card_ticks;
    if (!card_make_posted || (!card_made && now - card_make_ms >= 5000u)) {
        card_make_posted = true;
        card_make_ms = now;
        looper_io::post(make_card_job, 0);
    }
    if (card_reading && !card_read_done && now - card_read_ms >= 2000u) card_reading = false;   // a lost read
    if (card_read_done) {
        worker::barrier();
        card_read_done = card_reading = false;
        if (card_read_bytes == 4 * kCardWords && card_in[0] == kCardMagic && card_in[8] == card_check(card_in) &&
            card_in[1] != card_seen_seq) {
            card_seen_seq = card_in[1];
            card_fresh_ms = now;
            ++card_hits;
            card_words_in[0] = card_in[2];
            for (u32 i = 0; i < 4; ++i) card_words_in[1 + i] = card_in[3 + i];
        }
    }
    if (card_made && !card_reading && now - card_read_ms >= 500u) {
        card_reading = true;
        card_read_ms = now;
        looper_io::post(read_card_job, 0);
    }
    // The GUI's own bar count from play start (as the audio side's), for the playheads.
    const bool on = gui_sender.playing;
    const u32 within = gui_sender.ticks % kTicksPerBar;
    if (on && !gui_was_playing) gui_bar = 0;
    else if (on && within + kTicksPerBar / 2 < gui_within) ++gui_bar;
    gui_was_playing = on;
    gui_within = within;
    volatile u32* g = m::gui();
    if (!g) return;
    g[14] = card_hits;
    g[15] = card_ticks;
    const bool fresh = card_hits && now - card_fresh_ms < 10000u;
    if (!fresh) return;   // word 0 stops: the screen says no link
    for (u32 i = 0; i < 4; ++i) {
        const u32 word = card_words_in[1 + i];
        const u32 state = word & 3u;
        const u32 bars = state == m::kRec || state == m::kArmed ? (word >> 16) & 31u : (word >> 8) & 31u;
        const u32 n = bars ? bars : 1u;
        g[2 + 3 * i] = word;
        if (word & m::kHalf) {   // 004h: a 1/2 bar loop goes round twice a bar
            g[3 + 3 * i] = on ? within % (kTicksPerBar / 2) : 0u;
            g[4 + 3 * i] = kTicksPerBar / 2;
            continue;
        }
        g[3 + 3 * i] = on ? (gui_bar % n) * kTicksPerBar + within : 0u;
        g[4 + 3 * i] = n * kTicksPerBar;
    }
    const u32 head = card_words_in[0];
    g[1] = m::head_word(on, live_input::choice(kSlot) & 3u, gui_sender.bpm < 4096u ? gui_sender.bpm : (head >> 4) & 4095u, gui_bar);
    const u32 next = g[0] + 1u;
    g[0] = next ? next : 1u;
}
}
// Only the companion instrument's engine page offers turns.
void input_tick(const live_input::PanelState& state);
extern constexpr live_input::Panel input_panel = {"loopview", input_tick, on_engine_turn};
void input_tick(const live_input::PanelState& state) {
    looper_io::panel = state;
    const u32 tick_now = looper_io::now_ms();
    sender.tick(tick_now);
    // A Record chord whose release never came lets go, so the encoder 4 press works again.
    if (chord_held && tick_now - chord_at > kChordMs) {
        chord_held = false;
        sender.button(false);
        show("g: rec release lost");
    }
    engine_keys.tick(tick_now);   // 004g: first, so a loop command goes before transport frames
    gui_sender.tick(tick_now);
    debug_gui(tick_now);
    card_gui(tick_now);   // 004d
    project_tick(tick_now);   // 004e
    load_tick(tick_now);
    if (gui_save == kPreparing && prepared) {
        worker::barrier();
        prepared = false;
        if (!save_seq) {
            looper_io::popup("save: can't write the card");
            gui_save = kIdle;
            return;
        }
        command_bit = sender.command();
        gui_save = kWaiting;
        save_started = last_poll = looper_io::now_ms();
        return;
    }
    if (gui_save == kPreparing) {   // 004c: the prepare job has not run yet
        if (tick_now - save_started >= kPrepareGiveUpMs) {
            looper_io::popup("save: card busy, try again");
            gui_save = kIdle;
        } else if (tick_now - prepare_posted >= kRepostMs) {
            prepare_posted = tick_now;
            looper_io::post(prepare_job, command_bit ^ 1u);
        }
        return;
    }
    if (gui_save != kWaiting) return;
    const u32 now = looper_io::now_ms();
    if (polling && !polled && now - last_poll >= kRepostMs) polling = false;   // 004c: a lost poll job
    if (polled) {
        worker::barrier();
        polled = polling = false;
        if (answer_length) {
            looper_io::popup(answer);
            gui_save = kIdle;
            if (answer[0] == 's' && answer[1] == 'a' && answer[2] == 'v' && answer[3] == 'e' && answer[4] == 'd') {
                lp::copy(sidecar_key, save_key, sizeof sidecar_key);   // 004e
                no_manifest = false;
                lp::copy(gui_held_key, save_key, sizeof gui_held_key);
                looper_io::post(sidecar_job, 0);
            }
            return;
        }
    }
    if (now - save_started > kGiveUpMs) {
        looper_io::popup("save: no answer, try again");
        gui_save = kIdle;
        return;
    }
    if (!polling && now - last_poll >= kPollMs) {
        polling = true;
        last_poll = now;
        looper_io::post(poll_job, command_bit);
    }
}
extern constexpr Hooks hooks = Hooks().withProjectFile(project_file).with_queued_control(queued_control);
u32 encode_input(const u32* rows, u32);
constexpr live_input::Banks banks = {0, 6};
extern constexpr live_input::Controls input_controls = {
    {
        {"loop", slot_choices, 4, 0},
        {"bars", bar_choices, 6, 2},
        {"level", amounts, 16, 15},
        {"dry", amounts, 16, 15},
        {"decay", decays, 8, 2},
        {"rec to", after_take, 2, 0},
        {"limit", switches, 2, 1},
    },
    "m1 > loop", "m1 > more", nullptr, &banks, encode_input,
};
static_assert(::looper::messages::compatible(input_controls));
static_assert(kSlot == 0 && kBars == 1 && kLevel == 2);
u32 encode_input(const u32* rows, u32) {
    const u32 data = sender.active ? ::looper::messages::pack_side(input_controls, sender.payload)
                                   : ::looper::messages::pack_rows(input_controls, rows);
    if (sender.active && sender.row_due) {
        return data | sender.published_switches | (sender.command_bit << 22);
    }
    sender.row_due = false;
    sender.published_switches = sender.flags() & ((1u << 22) - 1u);
    return data | sender.flags();
}

::looper::Settings settings_of(const ::looper::messages::Input& p) {
    const u32* c = p.choices;
    ::looper::Settings s;
    s.slot = c[kSlot] & 3;
    s.bars = bar_counts[c[kBars] < 6 ? c[kBars] : 2];
    s.level = amount_q15[c[kLevel] & 15];
    s.level_index = c[kLevel] & 15;
    s.dry = amount_q15[c[kDry] & 15];
    s.decay = decay_q15[c[kDecay] & 7];
    s.rec_to_dub = c[kRecTo] != 0;
    s.limit = c[kLimit] != 0;
    return s;
}

u32 blocks_since_reset = 0x40000000u;
u32 last_slot_command;   // 004g: the last loop command frame seen
u32 mirror_slot, mirror_bpm;   // 004a: for the mirror

void accept_input(const ::looper::messages::Input& parameters) {
    // Presses arrive as a 3-bit count. The first block after a reset takes it as
    // the baseline, so a stale count never replays a press; but resets coming
    // block after block (003c) keep the count, or every press would be lost.
    // The command bit (Metronome + minus: save) likewise: a change is one request.
    u32 presses = 0;
    bool save = false;
    if (blocks_since_reset < 0x40000000u) ++blocks_since_reset;
    if (!baseline) baseline = true;
    else {
        presses = (parameters.presses - last_presses) & 7u;
        save = parameters.command != last_command;
    }
    last_presses = parameters.presses;
    last_command = parameters.command;
    // 004g: a loop command frame from the engine page, once per frame.
    u32 slot_cmd = 0;
    const u32 value = (parameters.side >> 2) & 0x1fffu;
    if ((parameters.side >> 31) && (parameters.side & kSideKind) && value >= kCommandMark) {
        if (value != last_slot_command) slot_cmd = value & 31u;
        last_slot_command = value;
    }
    const ::looper::Button button = {presses ? 1u : 0u, parameters.held != 0, save, parameters.command, slot_cmd};
    const opxy::Transport t = transport_of(parameters);
    armed_before = false;
    for (u32 i = 0; i < 4; ++i) armed_before = armed_before || engine.slot(i).state() == ::looper::Slot::kArmed;
    engine.prepare(settings_of(parameters), t, button);
    mirror_slot = parameters.choices[kSlot] & 3;
    mirror_bpm = t.bpm_x10;
    debug_audio(parameters, t, presses);
}
void prepare_input(const live_input::Parameters& values) {
    static ::looper::messages::Decoder decoder{};
    accept_input(decoder.read(input_controls, values.performance, looper_io::audio_transport()));
}
void reset_input() {
    if (blocks_since_reset > 8) baseline = false;
    blocks_since_reset = 0;
    engine.reset();
    if (kDebug && ++resets <= 3) event("a: reset (input restarted)");
}
// 004a: the state the Looper screen machine shows (mirror.hpp), after
// each block. Reads only; nothing here changes what the looper does.
void publish_mirror() {
    namespace m = ::opxy::looper_mirror;
    volatile u32* w = m::mirror();
    if (!w) return;
    for (u32 i = 0; i < 4; ++i) {
        const ::looper::Slot& s = engine.slot(i);
        const u32 state = s.state() == ::looper::Slot::kEmpty ? m::kEmpty : s.state() == ::looper::Slot::kArmed ? m::kArmed
                        : s.state() == ::looper::Slot::kRecording ? m::kRec : m::kLoop;
        const u32 mode = s.mode() == ::looper::Slot::kPlay ? m::kPlay : s.mode() == ::looper::Slot::kDub ? m::kDub : m::kStop;
        const bool rec = state == m::kRec;
        // 004h: 1/2 bar shows as 1 with its bit; reversed (or to be) has its own.
        w[2 + 3 * i] = m::slot_word(state, mode, s.will_play(), s.waiting_memory(), s.loop_bars(), s.armed_bars(), s.bars_setting ? s.bars_setting : 1) |
                       (s.reverse_wanted() ? m::kReverse : 0u) | (s.half() && state != m::kEmpty ? m::kHalf : 0u) |
                       (s.bars_setting == 0 ? m::kNextHalf : 0u) |
                       (state == m::kEmpty && engine.unloaded(i) ? m::kUnloaded : 0u) |
                       (state == m::kLoop && !s.undo_available() && !s.redo_available() ? m::kNoUndo : 0u);
        w[3 + 3 * i] = rec ? s.recorded() : s.position();
        w[4 + 3 * i] = rec ? s.target() : s.length();
    }
    w[1] = m::head_word(engine.playing(), mirror_slot, mirror_bpm, engine.bar_count());
    w[0] = w[0] + 1;
}
void process_input(i32* stereo) {
    if (kDebug)
        for (u32 f = 0; f < 128; ++f) {
            const i32 v = stereo[f] >> ::looper::input_shift;
            const u32 a = static_cast<u32>(v < 0 ? -v : v);
            if (a > input_peak) input_peak = a;
        }
    engine.process(stereo);
    if (kDebug) tones(stereo);
    publish_mirror();
    publish_card();   // 004d
}
}}}
