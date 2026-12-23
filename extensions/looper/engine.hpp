#pragma once
// Looper 003 core: up to four stereo 16-bit loops held in stock's sample pool,
// all phase locked to the project's bar grid, each with Looper 002's one-button
// Boss logic (record, overdub, stop, undo, clear). The pool is reached only from
// a posted background job (the Sample Studio pattern, Max Mockett, MIT). The
// audio path is integer only, never blocks and is bounded per 64-frame block.
#include <opxy/math/Q31.hpp>
#include <opxy/time/Transport.hpp>
#include <opxy/core/Types.hpp>
#include "limiter.hpp"

namespace looper {
using opxy::i16;
using opxy::i32;
using opxy::u32;

const u32 rate = 44100;
const u32 block = 64;
const u32 slots = 4;
const u32 unity = 32768;                      // Q15 gain of 1
const u32 double_window = rate * 2 / 5;       // 400 ms between two presses
const u32 hold_frames = rate * 2;             // 2 s press and hold
const u32 tentative_frames = rate * 21 / 10;  // an overdub stays revertible this long
const u32 grace_frames = rate / 10;           // a press up to 100 ms late still starts on the downbeat
const u32 ring_frames = 32768;                // 0.74 s of input history (a power of two)
const u32 ring_margin = 2 * block;
const u32 commit_per_block = 4096;
const u32 catch_up_per_block = 8192;
const u32 swap_per_block = 2048;
const u32 reverse_per_block = 1024;           // 004h: frame pairs a reversal swaps a block (about 1 s for 16 bars at 120)
const u32 resync_tolerance = 128;             // frames of drift before a downbeat re-aligns
const u32 ticks_per_bar = 384;                // 4/4 at 96 PPQN
const u32 fade = 220;                         // 5 ms seams, jumps and gain ramps
const u32 max_take = 1u << 22;                // 95.1 s, one slot's longest loop
const u32 arena_cap = 32u << 20;              // pool bytes all slots together may hold
const u32 input_shift = 7;                    // Aux input full scale (2^22, nine bits of headroom) to 16-bit
const u32 repost_blocks = 1400;               // a job not run within ~2 s is posted again
const u32 retire_slots = 16;
// Saving (003b): a copy of the loop in the audio block, then the WAV on the worker.
const u32 save_copy_plain = 2048;             // frames a block while nothing else is in motion (32x the playhead)
const u32 save_copy_busy = 512;               // ...and while a commit, swap or tentative layer runs (8x)
const u32 save_chunk_frames = 8192;           // 32 KB a worker step, as Sample Studio writes
const u32 save_probes = 64;                   // file names tried a worker step
const u32 save_numbers = 999;
const u32 save_restarts = 64;                 // copies restarted by edits before giving up
const u32 wav_header_bytes = 44;

// Frames in `bars` bars of 4/4 at bpm_x10 tenths of BPM, rounded.
inline u32 bar_frames(u32 bars, u32 bpm_x10) {
    return bpm_x10 ? (bars * 105840000u + bpm_x10 / 2) / bpm_x10 : 0;
}
inline u32 toward(u32 value, u32 target, u32 step) {
    if (value < target) return target - value > step ? value + step : target;
    return value - target > step ? value - step : target;
}
inline i32 lo(u32 x) { return static_cast<i16>(x & 0xffffu); }
inline i32 hi(u32 x) { return static_cast<i16>(x >> 16); }
inline u32 pack(i32 l, i32 r) { return (static_cast<u32>(l) & 0xffffu) | (static_cast<u32>(r) << 16); }
inline i32 sat16(i32 v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
// a * w + b * (1 - w), per channel, w in Q15.
inline u32 blend(u32 a, u32 b, i32 w) {
    const i32 v = static_cast<i32>(unity) - w;
    return pack((lo(a) * w + lo(b) * v) >> 15, (hi(a) * w + hi(b) * v) >> 15);
}
inline u32 scale(u32 a, i32 w) { return pack((lo(a) * w) >> 15, (hi(a) * w) >> 15); }

struct Settings {
    u32 slot;               // the slot the button and the slot rows act on, 0-3
    u32 bars;               // 1, 2, 4, 8 or 16: that slot's next take (004h: 0 is 1/2 bar)
    u32 level;              // that slot's level, Q15
    u32 dry, decay;         // Q15
    bool rec_to_dub;        // closing a take goes to overdub instead of play
    bool limit;
    u32 level_index;        // 004h: the level row's choice (0-15), saved with the set
};
inline Settings defaults() {
    Settings s;
    s.slot = 0; s.bars = 2; s.level = unity;
    s.dry = unity; s.decay = unity;
    s.rec_to_dub = false; s.limit = true;
    s.level_index = 15;
    return s;
}
// Button input for one block: presses since the last block, and the held level;
// save: a save was asked for this block (003b), with the command bit it came on.
struct Button { u32 presses; bool held; bool save; u32 save_bit; u32 slot_cmd; };
// 004g: the Looper screen's engine-page encoders act on one loop each (slot_cmd: op << 2 | loop).
enum SlotOp : u32 { kSlotNone, kSlotDown, kSlotUp, kSlotHold, kSlotMute, kSlotFwd, kSlotRev };
// 004h: the level row's steps (Q15), as the Aux 5 Shift page's "0%".."100%".
const u32 level_steps[16] = {0, 2185, 4369, 6554, 8738, 10923, 13107, 15292,
                             17476, 19661, 21845, 24030, 26214, 28399, 30583, 32768};
// 004h: the length row's choices in order: 1/2 bar (0), then 1, 2, 4, 8 and 16 bars.
inline u32 bars_index(u32 bars) { return bars == 0 ? 0 : bars == 1 ? 1 : bars == 2 ? 2 : bars == 4 ? 3 : bars == 8 ? 4 : 5; }
inline u32 bars_of_index(u32 i) { return i == 0 ? 0 : 1u << (i - 1 < 5 ? i - 1 : 1); }

// The folder and names a save uses (all under stock's user samples, which MTP shows).
const char save_folder[] = "/fat32/samples/user/looper/";
const char save_temporary[] = "/fat32/samples/user/looper/.save.tmp";
const char result_temporary[] = "/fat32/samples/user/looper/.result.tmp";
inline u32 append(char* out, u32 size, u32 n, const char* text) {
    for (; text && *text && n + 1 < size; ++text) out[n++] = *text;
    out[n] = 0;
    return n;
}
inline u32 append_number(char* out, u32 size, u32 n, u32 value, u32 digits = 1) {
    char t[12];
    u32 k = 0;
    do { t[k++] = static_cast<char>('0' + value % 10); value /= 10; } while (value && k < 11);
    while (k < digits && k < 11) t[k++] = '0';
    while (k && n + 1 < size) out[n++] = t[--k];
    out[n] = 0;
    return n;
}
// .result-0 or .result-1: the answer to the save that came on that command bit.
inline void result_path(char* out, u32 size, u32 bit) {
    u32 n = append(out, size, 0, save_folder);
    n = append(out, size, n, ".result-");
    append_number(out, size, n, bit & 1u);
}
// loop-2-4bars-120bpm-003.wav (a tempo with tenths: 120_5bpm; MTP shows no other dot).
// 004e: a loop set's files start with the project's name instead of "loop".
inline u32 save_name(char* out, u32 size, u32 slot, u32 bars, u32 bpm_x10, u32 number, const char* prefix = "loop") {
    u32 n = append(out, size, 0, prefix);
    n = append(out, size, n, "-");
    n = append_number(out, size, n, slot + 1);
    n = append(out, size, n, "-");
    if (bars == 0) n = append(out, size, n, "1_2bar-");   // 004h: a 1/2 bar loop (no slash in a name)
    else {
        n = append_number(out, size, n, bars);
        n = append(out, size, n, bars == 1 ? "bar-" : "bars-");
    }
    n = append_number(out, size, n, bpm_x10 / 10);
    if (bpm_x10 % 10) { n = append(out, size, n, "_"); n = append_number(out, size, n, bpm_x10 % 10); }
    n = append(out, size, n, "bpm-");
    n = append_number(out, size, n, number, 3);
    return append(out, size, n, ".wav");
}
inline void put16(unsigned char* p, u32 v) { p[0] = v & 255u; p[1] = (v >> 8) & 255u; }
inline void put32(unsigned char* p, u32 v) { put16(p, v); put16(p + 2, v >> 16); }
// A 44-byte PCM WAV header: stereo, 16-bit, 44.1 kHz, `frames` frames.
inline void wav_header(unsigned char* h, u32 frames) {
    const u32 data = frames * 4u;
    const char* tag = "RIFF\0\0\0\0WAVEfmt ";
    for (u32 i = 0; i < 16; ++i) h[i] = static_cast<unsigned char>(tag[i]);
    put32(h + 4, 36u + data);
    put32(h + 16, 16); put16(h + 20, 1); put16(h + 22, 2);
    put32(h + 24, rate); put32(h + 28, rate * 4u); put16(h + 32, 4); put16(h + 34, 16);
    h[36] = 'd'; h[37] = 'a'; h[38] = 't'; h[39] = 'a';
    put32(h + 40, data);
}

// ---- Loop sets (004e): every loop of a project, saved and restored together ----
// A set is a small manifest, sets/<key>.set, naming one WAV per filled slot (the WAVs
// sit beside the single saves, so a Mac sees them as ordinary samples). The screen
// board names the set (the project's key, project.hpp) and asks through
// .request; the audio board answers loads in .loaded and saves in .result-<bit>.
const char sets_folder[] = "/fat32/samples/user/looper/sets/";
// 004f: WAV names a Save As copy shares with another project (48-byte records), never
// deleted by the cleanup after a save.
const char keep_file[] = "/fat32/samples/user/looper/sets/.keep";
const char set_temporary[] = "/fat32/samples/user/looper/sets/.set.tmp";
const char request_file[] = "/fat32/samples/user/looper/.request";
const char loaded_file[] = "/fat32/samples/user/looper/.loaded";
const char loaded_temporary[] = "/fat32/samples/user/looper/.loaded.tmp";
const u32 key_bytes = 40, name_bytes = 48;
const u32 set_magic = 0x534c4d46u, set_version = 1;   // "FMLS"
const u32 request_magic = 0x514c4d46u;                 // "FMLQ"
const u32 loaded_magic = 0x414c4d46u;                  // "FMLA"
const u32 load_chunk_frames = 8192;
const u32 notice_blocks = 800;                         // 004f: about 1.2 s a progress note stays                    // 32 KB a worker step, as saves write
enum SetOp : u32 { kOpNone, kOpSave, kOpLoad };
// 004f: a load also names the project being left (away), for the autosave of its loops.
struct Request { u32 magic, seq, op; char key[key_bytes]; char away[key_bytes]; u32 check; };
struct SetEntry { u32 used, slot, frames, bars, bpm_x10, play; char name[name_bytes]; };
struct SetFile { u32 magic, version, count; SetEntry e[slots]; u32 check; };
// 004h: a loop's direction, 1/2 bar and the length and level choices ride in its
// entry's name bytes after the name's end (names stay under 43 characters), so the
// set stays version 1 and 004e-004g sets (no mark) load as before: forward, the
// level as it is. Byte 44 the mark, 45 flags (bit 0 reverse, bit 1 a 1/2 bar loop,
// bits 4-6 the length choice + 1), 46 the level choice + 1.
const unsigned char extras_mark = 0xA5;
struct Extras { bool reverse, half; u32 bars_index, level_index; };   // an index 16: none
inline void put_extras(SetEntry& e, const Extras& x) {
    u32 n = 0;
    while (n < name_bytes && e.name[n]) ++n;
    if (n > 42) return;
    e.name[44] = static_cast<char>(extras_mark);
    e.name[45] = static_cast<char>((x.reverse ? 1u : 0u) | (x.half ? 2u : 0u) | (x.bars_index < 6 ? (x.bars_index + 1) << 4 : 0u));
    e.name[46] = static_cast<char>(x.level_index < 16 ? x.level_index + 1 : 0u);
}
inline Extras get_extras(const SetEntry& e) {
    Extras x = {false, false, 16, 16};
    u32 n = 0;
    while (n < name_bytes && e.name[n]) ++n;
    if (n > 42 || static_cast<unsigned char>(e.name[44]) != extras_mark) return x;
    const u32 f = static_cast<unsigned char>(e.name[45]), l = static_cast<unsigned char>(e.name[46]);
    x.reverse = (f & 1u) != 0;
    x.half = (f & 2u) != 0 && e.bars == 1;
    x.bars_index = ((f >> 4) & 7u) >= 1 && ((f >> 4) & 7u) <= 6 ? ((f >> 4) & 7u) - 1 : 16;
    x.level_index = l >= 1 && l <= 16 ? l - 1 : 16;
    return x;
}
// 004f: stage 1 is progress ("saving loops", "loading loops"); stage 0 the answer, with
// the autosave's outcome (note) before the load's (text).
// 004h: bank, each loop's length and level choices + 1 (0: none), for the GUI's rows.
struct Loaded { u32 magic, seq, stage; char note[32]; char text[32]; unsigned char bank[slots][2]; };
// FNV-1a over the bytes before the last word.
inline u32 check_of(const void* p, u32 bytes) {
    const unsigned char* b = static_cast<const unsigned char*>(p);
    u32 h = 2166136261u;
    for (u32 i = 0; i + 4 < bytes; ++i) h = (h ^ b[i]) * 16777619u;
    return h;
}
template <class T> inline void seal(T& t) { t.check = check_of(&t, sizeof t); }
template <class T> inline bool sealed(const T& t) { return t.check == check_of(&t, sizeof t); }
// 1..39 of [a-z0-9_-], NUL terminated within key_bytes.
inline bool key_ok(const char* k) {
    u32 n = 0;
    for (; n < key_bytes && k[n]; ++n) {
        const char c = k[n];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return n > 0 && n < key_bytes;
}
// A file name in the looper folder: 1..47 characters, no slash, not hidden, NUL terminated.
inline bool name_ok(const char* s) {
    u32 n = 0;
    for (; n < name_bytes && s[n]; ++n) if (s[n] == '/' || s[n] < 32) return false;
    return n > 0 && n < name_bytes && s[0] != '.';
}
inline void set_path(char* out, u32 size, const char* key) {
    u32 n = append(out, size, 0, sets_folder);
    n = append(out, size, n, key);
    append(out, size, n, ".set");
}
// Card rename refuses an existing destination. Keep the old metadata until
// the new file is closed and installed. Retry an interrupted rollback on read.
template<class M> bool recover_metadata(const char* path) {
    char backup[136];
    const u32 n = append(backup, sizeof backup, 0, path);
    if (n + 5 > sizeof backup) return false;
    append(backup, sizeof backup, n, ".bak");
    return M::file_exists(path) || !M::file_exists(backup) || M::rename_file(backup, path);
}
template<class M> bool replace_metadata(const char* temporary, const char* path) {
    char backup[136];
    const u32 n = append(backup, sizeof backup, 0, path);
    if (n + 5 > sizeof backup || !recover_metadata<M>(path)) return false;
    append(backup, sizeof backup, n, ".bak");
    const bool prior = M::file_exists(path);
    if (prior) {
        if (M::file_exists(backup)) M::remove_file(backup);
        if (!M::rename_file(path, backup)) return false;
    }
    if (!M::rename_file(temporary, path)) {
        if (prior) M::rename_file(backup, path);
        return false;
    }
    if (prior) M::remove_file(backup);
    return true;
}
// An empty read can indicate a card error. Require an explicit final record
// before deleting a WAV or publishing a shorter index. An older reader treats
// this record as a nonmatching name. Never truncate an unverified index.
inline constexpr char keep_end[name_bytes] = ".end";
const u32 keep_limit = 512;
template<class M> bool finish_keep() {
    auto f = M::file_open(keep_file, "ab");
    if (!f) return false;
    const bool ok = M::file_write(keep_end, 1, name_bytes, f) == name_bytes;
    return M::file_close(f) && ok;
}
template<class M, class Visitor> bool read_keep(Visitor visit) {
    if (!recover_metadata<M>(keep_file)) return false;
    for (u32 pass = 0; pass < 2; ++pass) {
        auto f = M::file_open(keep_file, "rb");
        if (!f) {
            // Create a missing index without erasing an unreadable one.
            auto empty = M::file_open(keep_file, "ab");
            if (!empty || !M::file_close(empty)) return false;
            f = M::file_open(keep_file, "rb");
            if (!f) return false;
        }
        bool done = false, ok = true;
        {
            char record[name_bytes];
            for (u32 i = 0; i <= keep_limit + 4; ++i) {
                const u32 n = M::file_read(record, 1, name_bytes, f);
                if (!n) break;
                if (n != name_bytes) { ok = false; break; }
                if (record[0] == '.') {
                    done = true;
                    for (u32 j = 0; j < name_bytes; ++j)
                        if (record[j] != keep_end[j]) ok = false;
                    if (i == keep_limit + 4) ok = false;
                    continue;
                }
                if (done || i >= keep_limit || !name_ok(record) || !visit(record, i, pass)) { ok = false; break; }
            }
            if (!M::file_close(f) || !ok) return false;
            if (done) return true;
        }
        if (pass || !finish_keep<M>()) return false;
    }
    return false;
}
// The project's name from its key ("song-1a2b3c4d" -> "song"), for the WAV names.
inline void key_name(const char* key, char* out, u32 size) {
    u32 n = 0;
    while (key[n] && n < key_bytes) ++n;
    if (n > 9 && key[n - 9] == '-') n -= 9;
    u32 k = 0;
    for (; k < n && k < 16 && k + 1 < size; ++k) out[k] = key[k];
    out[k] = 0;
    if (!k) append(out, size, 0, "loop");
}

// The shared bar grid for one block.
struct Clock {
    bool playing, started, stopped, downbeat;
    u32 bpm_x10, bar_count, downbeat_bar, since_downbeat;
    u32 now, downbeat_frame, valid_from;   // absolute frames
};

class Slot {
public:
    static bool steady_enabled;   // tests compare the fast path against the general one
    enum State { kEmpty, kArmed, kRecording, kLoop };
    enum Mode { kStop, kPlay, kDub };

    // Settings from the slot rows (kept while another slot is selected).
    u32 bars_setting, level_target;
    u32 level_index;   // 004h: the level row's choice behind level_target (for the set)
    // Memory: the block in use, what it holds, and the request this slot waits for.
    u32* mem;
    u32 mem_frames, mem_bytes;
    bool mem_undo;
    u32 want_serial;      // 0: not waiting
    u32 request_frames, request_min;   // a request for the engine to send (0: none)
    u32* drop;            // a block for the engine to give back
    u32 drop_bytes;

    void init() {
        bars_setting = 2; level_target = unity; level_index = 15;
        mem = nullptr; mem_frames = mem_bytes = 0; mem_undo = false;
        want_serial = request_frames = request_min = 0;
        drop = nullptr; drop_bytes = 0;
        level_ = unity;
        edits_ = 0;
        want_rev_ = false;
        clear_all();
    }

    State state() const { return state_; }
    Mode mode() const { return mode_; }
    u32 length() const { return length_; }
    u32 position() const { return pos_; }
    u32 loop_bars() const { return loop_bars_; }
    u32 target() const { return rec_target_; }
    u32 recorded() const { return rec_; }
    u32 armed_bars() const { return arm_bars_; }
    bool undo_available() const { return undo_valid_ && !undone_; }
    bool redo_available() const { return undo_valid_ && undone_; }
    bool busy() const { return committing_ || swapping_ || reversing_; }
    bool tentative() const { return tent_active_; }
    u32 play_gain() const { return play_gain_; }
    u32 resyncs() const { return resyncs_; }
    bool will_play() const { return state_ == kLoop && (mode_ != kStop || stopped_by_transport_); }
    bool waiting_memory() const { return (state_ == kArmed || state_ == kRecording) && !mem; }
    u32 sample(u32 i) const { return read(i); }
    bool audible() const { return play_gain_ || play_target(); }
    bool clear_pending() const { return clear_pending_; }
    // ---- 004h: direction and 1/2 bar ----
    bool half() const { return half_; }                 // the loop (or the take) is 1/2 bar
    bool reverse_wanted() const { return want_rev_; }   // E3's choice (kept for the next take)
    bool reversed() const { return rev_; }              // the memory holds the loop backwards
    bool reversing() const { return reversing_ || flip_wait_; }
    u32 name_bars() const { return half_ ? 0 : loop_bars_; }   // for a WAV's name (0: 1/2 bar)
    void set_reverse(bool r) { want_rev_ = r; }
    // Each block: a loop whose direction differs from E3's turns round at a quiet
    // moment (no overdub, seam, layer or undo in motion), fading out for 5 ms first
    // when it is heard. Its frames swap ends a few thousand a block (the backup with
    // them); reads meanwhile map through, so it plays straight on after the fade.
    void direction(const Clock& c) {
        if (state_ != kLoop || want_rev_ == rev_ || reversing_) { flip_wait_ = false; return; }
        if (mode_ == kDub) to_mode(c, kPlay, false);   // an overdub ends first (kept)
        if (tent_active_ || committing_ || swapping_ || post_active_ || dub_gain_ || clear_pending_ || jump_left_) return;
        if (play_gain_) { flip_wait_ = true; return; }
        flip_wait_ = false;
        start_reverse();
    }
    // ---- For a save (003b): a copy of the loop as it sounds now ----
    // Counts every change to the loop other than writing at the playhead (jumps,
    // undo, a dropped overdub, seams, a clear), so a copy can tell it must restart.
    u32 edits() const { return edits_; }
    u32 loop_bpm_x10() const { return loop_bpm_x10_; }
    // A loop a save can start copying: no seam, tentative layer or clear pending.
    bool settled() const { return state_ == kLoop && !post_active_ && !tent_active_ && !clear_pending_ && !reversing_ && !flip_wait_; }
    // Frames [from, from + n) of what the loop plays, wrapping, into out (same indices).
    // 004h: always forward, so a reversed loop's WAV is the audio as recorded.
    void copy(u32* out, u32 from, u32 n) const {
        if (!tent_active_ && !committing_ && !swapping_ && !rev_ && !reversing_) {   // the loop is mem itself: two straight runs
            const u32 first = length_ - from < n ? length_ - from : n;
            for (u32 k = 0; k < first; ++k) out[from + k] = mem[from + k];
            for (u32 k = 0; k < n - first; ++k) out[k] = mem[k];
            return;
        }
        u32 i = from;
        for (u32 k = 0; k < n; ++k) {
            out[i] = read(rev_ ? length_ - 1 - i : i);
            if (++i == length_) i = 0;
        }
    }

    // ---- Memory handoff (engine) ----
    bool needs_memory() const { return (state_ == kArmed || state_ == kRecording) && !mem; }
    void adopt(u32* p, u32 frames, u32 bytes, bool undo) {
        want_serial = 0;
        if (!p) { clear_all(); return; }   // no room: back to empty, pass-through
        mem = p; mem_frames = frames; mem_bytes = bytes; mem_undo = undo;
        while (arm_bars_ > 1 && rec_target_ > mem_frames) {
            arm_bars_ >>= 1;
            rec_target_ = bar_frames(arm_bars_, bpm_at_arm_);
        }
        if (rec_target_ > mem_frames) { clear_all(); return; }
        if (state_ == kRecording) loop_bars_ = arm_bars_;
    }

    // ---- A loop read back from the card (004e), into an empty slot ----
    // As a take that just closed, without the seam (the file has it): on the bar grid
    // at once while the sequencer runs (fading in), else waiting for it to start.
    void install(const Clock& c, u32* p, u32 frames, u32 bytes, bool undo, u32 bars, u32 bpm_x10, bool play,
                 bool half = false, bool reverse = false) {
        clear_all();   // already empty: nothing to give back
        half_ = half && bars == 1;   // 004h: the WAV is forward; direction() turns it round
        want_rev_ = reverse;
        mem = p; mem_frames = frames; mem_bytes = bytes; mem_undo = undo;
        state_ = kLoop;
        length_ = rec_ = rec_target_ = frames;
        loop_bars_ = arm_bars_ = bars;
        loop_bpm_x10_ = bpm_at_arm_ = bpm_x10;
        play_gain_ = dub_gain_ = 0;
        if (play && c.playing) { mode_ = kPlay; pos_ = locked_position(c); }
        else { mode_ = kStop; stopped_by_transport_ = play; pos_ = 0; }
    }

    // Lets go of whatever the slot holds (004e, another project's set comes): a loop
    // fades out first, as a clear does.
    void discard() { clear(); }

    // ---- Per block, before the audio ----
    void transport(const Clock& c, bool rec_to_dub) {
        if (state_ == kArmed && c.playing && c.downbeat && c.bar_count % arm_bars_ == 0) begin_take(c, c.now, rec_to_dub);
        if (state_ == kRecording && c.stopped) { clear_all(); return; }
        if (state_ != kLoop || !loop_bars_) return;
        if (c.started) {
            // A loop that was playing restarts from its top with the sequencer, in play.
            if (mode_ != kStop || stopped_by_transport_) {
                if (!play_gain_) { pos_ = 0; ++edits_; }
                else jump(0);
                mode_ = kPlay;
                stopped_by_transport_ = false;
                dub_tentative_req_ = false;
            }
            return;
        }
        if (c.stopped && mode_ != kStop) { mode_ = kStop; stopped_by_transport_ = true; dub_tentative_req_ = false; return; }
        if (c.downbeat && mode_ != kStop && play_gain_ && !jump_left_) {
            const u32 k = c.bar_count % loop_bars_;
            const bool matched = tempo_matches(c.bpm_x10);
            if (!matched && k) return;   // another tempo: realign only at the loop's own start
            const u32 expected = matched ? (k * length_) / loop_bars_ : 0;
            const u32 ahead = offset(pos_, expected), behind = length_ - ahead;
            if (ahead > resync_tolerance && behind > resync_tolerance) { jump(expected); ++resyncs_; }
        }
    }
    void tentative_check(const Clock& c, bool holding) {
        if (!holding && c.now - tent_press_ > double_window) {
            if (tent_active_) commit();
            dub_tentative_req_ = false;
        }
    }

    // ---- Button ----
    void press(const Clock& c, bool rec_to_dub) {
        press_state_ = state_;
        press_will_ = will_play();
        switch (state_) {
        case kEmpty: arm(c, rec_to_dub); break;
        case kArmed: clear_all(); break;
        case kRecording: after_rec_dub_ = !after_rec_dub_; break;   // choose what follows the take
        case kLoop:
            if (!c.playing) {
                // Sequencer stopped: choose whether the loop plays when it starts.
                const bool will = will_play();
                mode_ = kStop;
                stopped_by_transport_ = !will;
            } else if (mode_ == kPlay) to_mode(c, kDub, true);
            else if (mode_ == kDub) to_mode(c, kPlay, false);
            else {
                stopped_by_transport_ = false;
                mode_ = kPlay;
                pos_ = locked_position(c);
                ++edits_;
            }
            break;
        }
    }
    void double_press(const Clock& c) {
        (void)c;
        if (state_ == kRecording || state_ == kArmed) { clear_all(); return; }
        if (state_ != kLoop) return;
        if (tent_active_) cancel_tentative();
        mode_ = kStop;
        stopped_by_transport_ = false;
        dub_tentative_req_ = false;
    }
    void hold(const Clock& c) {
        if (state_ != kLoop || press_state_ != kLoop) return;
        if (!press_will_) { mode_ = kStop; stopped_by_transport_ = false; clear(); return; }
        if (tent_active_) cancel_tentative();
        dub_tentative_req_ = false;
        if (c.playing) mode_ = kPlay;
        else { mode_ = kStop; stopped_by_transport_ = true; }
        toggle_undo();
    }

    // A discontinuity (monitoring stopped, source changed, a skipped block).
    void reset() {
        if (state_ == kRecording) { state_ = kArmed; rec_ = 0; }
        else if (post_active_) { post_active_ = false; seam_fade(); }
        // A reset also ends gesture detection. Discard unconfirmed input.
        if (tent_active_ || dub_tentative_req_) {
            if (tent_active_) cancel_tentative();
            dub_tentative_req_ = false;
            if (mode_ == kDub) mode_ = kPlay;
        }
        play_gain_ = dub_gain_ = 0;
        sess_active_ = false;
        jump_left_ = 0;
    }

    // ---- Per block, the audio ----
    void background() {
        if (committing_) commit_step();
        else if (swapping_) swap_step();
        else if (reversing_) reverse_step();
    }
    // Copies what the ring holds of a take that started before its memory came.
    void catch_up(const Clock& c, const u32* ring) {
        if (state_ != kRecording) return;
        const u32 at = rec_start_ + rec_;
        const u32 lag = c.now - at;
        const bool lost = static_cast<i32>(rec_start_ - c.valid_from) < 0 ||
                          (mem ? lag > ring_frames - ring_margin : c.now - rec_start_ > ring_frames - ring_margin);
        if (lost) { state_ = kArmed; rec_ = 0; return; }   // missed: the next downbeat of its length
        if (!mem) return;
        // At most catch_up_per_block a block, so a late start costs a few blocks, not one.
        const u32 n = lag < catch_up_per_block ? lag : catch_up_per_block;
        for (u32 i = 0; i < n && rec_ < rec_target_; ++i) mem[rec_++] = ring[(at + i) & (ring_frames - 1)];
    }
    // One block: records, plays and overdubs; adds what it plays to acc (Aux scale).
    void process(const Clock& c, const u32* in, i32* acc, u32 decay) {
        if (state_ == kEmpty || state_ == kArmed) return;
        u32 f = 0;
        if (state_ == kRecording) {
            if (!mem) return;
            for (; f < block && state_ == kRecording; ++f) {
                if (rec_start_ + rec_ != c.now + f) continue;
                mem[rec_++] = in[f];
                if (rec_ == rec_target_) { close(); to_mode(c, after_rec_dub_ ? kDub : kPlay, false); }
            }
        }
        if (state_ != kLoop) return;
        if (f == 0 && steady_enabled && steady()) { steady_block(in, acc, decay); return; }
        for (; f < block; ++f) {
            const u32 heard = loop_frame(in[f], decay);
            level_ = toward(level_, level_target, 32);
            const i32 g = static_cast<i32>((level_ * play_gain_) >> 15);
            if (g) {
                acc[2 * f] += (lo(heard) * g) >> (15 - input_shift);
                acc[2 * f + 1] += (hi(heard) * g) >> (15 - input_shift);
            }
        }
    }
    // After the block: a clear waits for the loop to fade out.
    void after_block() { if (clear_pending_ && !play_gain_) clear_all(); }

private:
    State state_;
    Mode mode_;
    u32 length_, pos_, rec_, rec_target_, rec_start_;
    u32 play_gain_, dub_gain_, level_;
    bool post_active_; u32 post_, post_len_, post_w_, post_step_;
    bool stopped_by_transport_;
    u32 loop_bars_, loop_bpm_x10_, arm_bars_, bpm_at_arm_;
    bool after_rec_dub_;
    u32 jump_left_, jump_from_, jump_w_, jump_step_, resyncs_;
    State press_state_; bool press_will_;
    bool dub_tentative_req_, tent_active_; u32 tent_start_, tent_n_, tent_press_;
    bool committing_; u32 commit_k_, commit_from_;
    bool sess_active_, undo_valid_, undone_, swapping_; u32 sess_start_, sess_written_, swapped_;
    bool clear_pending_;
    u32 edits_;
    bool half_, want_rev_, rev_, reversing_, flip_wait_; u32 rev_done_;   // 004h

    void clear_all() {
        ++edits_;
        if (mem) { drop = mem; drop_bytes = mem_bytes; }
        mem = nullptr; mem_frames = mem_bytes = 0; mem_undo = false;
        want_serial = request_frames = request_min = 0;
        state_ = kEmpty; mode_ = kStop;
        length_ = pos_ = rec_ = rec_target_ = rec_start_ = 0;
        play_gain_ = dub_gain_ = 0;
        post_active_ = false; post_ = post_len_ = post_w_ = post_step_ = 0;
        loop_bars_ = loop_bpm_x10_ = arm_bars_ = bpm_at_arm_ = 0;
        after_rec_dub_ = stopped_by_transport_ = false;
        jump_left_ = jump_from_ = jump_w_ = jump_step_ = 0;
        resyncs_ = 0;
        press_state_ = kEmpty; press_will_ = false;
        dub_tentative_req_ = tent_active_ = committing_ = false;
        tent_start_ = tent_n_ = tent_press_ = commit_k_ = commit_from_ = 0;
        sess_active_ = undo_valid_ = undone_ = swapping_ = false;
        sess_start_ = sess_written_ = swapped_ = 0;
        clear_pending_ = false;
        half_ = rev_ = reversing_ = flip_wait_ = false;   // E3's choice (want_rev_) stays, as the length does
        rev_done_ = 0;
    }

    // The loop comes first, followed by optional undo and tentative storage.
    u32 tent_cap() const { return length_ < tentative_frames ? length_ : tentative_frames; }
    bool undo_room() const { return mem_undo && length_ && 2 * length_ + tent_cap() <= mem_frames_total(); }
    u32 mem_frames_total() const { return mem_bytes / 4; }
    u32* backup() { return mem + length_; }
    const u32* backup() const { return mem + length_; }
    u32 tent_offset() const { return undo_room() ? 2 * length_ : length_; }
    bool tentative_room() const { return tent_offset() + tent_cap() <= mem_frames_total(); }
    u32* tent() { return mem + tent_offset(); }
    const u32* tent() const { return mem + tent_offset(); }
    u32 offset(u32 i, u32 start) const { return i >= start ? i - start : i + length_ - start; }

    u32 play_target() const {
        return state_ == kLoop && !clear_pending_ && !flip_wait_ && (mode_ == kPlay || mode_ == kDub) ? unity : 0;
    }
    u32 dub_target() const {
        // Without scratch space, wait for a single press before writing to the only copy.
        if (dub_tentative_req_ && !tentative_room()) return 0;
        // A commit runs ahead of the playhead and never meets the live layer, so the
        // overdub carries on through it (002 let it dip for a few blocks there).
        return state_ == kLoop && !clear_pending_ && !post_active_ && !swapping_ && !reversing_ && !flip_wait_ && mode_ == kDub ? unity : 0;
    }
    bool tempo_matches(u32 bpm_x10) const {
        if (!loop_bpm_x10_ || !bpm_x10) return false;
        const u32 a = bpm_x10, b = loop_bpm_x10_;
        const u32 d = a > b ? a - b : b - a;
        return d * 200 <= b;  // within 0.5%
    }
    // Where a loop of this length is on the bar grid now.
    u32 locked_position(const Clock& c) const {
        if (!c.playing || !loop_bars_) return 0;
        if (half_) return length_ ? c.since_downbeat % length_ : 0;   // 004h: twice a bar
        const u32 bar = length_ / loop_bars_;
        const u32 within = c.since_downbeat < bar ? c.since_downbeat : bar - 1;
        const u32 p = (c.bar_count % loop_bars_) * bar + within;
        return p < length_ ? p : 0;
    }
    void jump(u32 to) {
        ++edits_;
        if (!play_gain_) { pos_ = to; return; }
        const u32 n = fade < length_ / 4 ? fade : length_ / 4;
        if (!n) { pos_ = to; return; }
        jump_from_ = pos_; pos_ = to;
        jump_left_ = n; jump_w_ = 0; jump_step_ = unity / n;
    }
    void to_mode(const Clock& c, Mode m, bool tentative) {
        mode_ = m;
        dub_tentative_req_ = m == kDub && tentative;
        if (m == kDub) tent_press_ = c.now;
    }

    // ---- Takes ----
    void arm(const Clock& c, bool rec_to_dub) {
        if (!c.bpm_x10) return;   // no tempo: nothing to lock to
        half_ = bars_setting == 0;   // 004h: 1/2 bar, from any downbeat
        u32 bars = bars_setting ? bars_setting : 1;
        while (bars > 1 && bar_frames(bars, c.bpm_x10) > max_take) bars >>= 1;
        state_ = kArmed;
        arm_bars_ = bars;
        bpm_at_arm_ = c.bpm_x10;
        rec_target_ = take_frames(bars, c.bpm_x10);
        if (!mem) { request_frames = rec_target_; request_min = take_frames(1, c.bpm_x10); }
        // Just after a downbeat of its length: keep what was played since it.
        if (c.playing && c.since_downbeat <= grace_frames && c.downbeat_bar % bars == 0 &&
            static_cast<i32>(c.downbeat_frame - c.valid_from) >= 0)
            begin_take(c, c.downbeat_frame, rec_to_dub);
    }
    void begin_take(const Clock& c, u32 start, bool rec_to_dub) {
        bpm_at_arm_ = c.bpm_x10 ? c.bpm_x10 : bpm_at_arm_;
        rec_target_ = take_frames(arm_bars_, bpm_at_arm_);
        if (mem) {
            while (arm_bars_ > 1 && rec_target_ > mem_frames) { arm_bars_ >>= 1; rec_target_ = bar_frames(arm_bars_, bpm_at_arm_); }
            if (rec_target_ > mem_frames) { clear_all(); return; }
        }
        state_ = kRecording;
        rec_start_ = start;
        rec_ = 0;
        loop_bars_ = arm_bars_;
        loop_bpm_x10_ = bpm_at_arm_;
        after_rec_dub_ = rec_to_dub;
    }
    u32 take_frames(u32 bars, u32 bpm_x10) const { return half_ ? bar_frames(1, bpm_x10) / 2 : bar_frames(bars, bpm_x10); }
    void close() {
        ++edits_;
        state_ = kLoop;
        length_ = rec_;
        pos_ = 0;
        play_gain_ = dub_gain_ = 0;
        undo_valid_ = undone_ = false;
        post_active_ = true;   // the input carries on: blend what follows into the loop's head
        post_ = 0;
        post_len_ = fade < length_ / 4 ? fade : length_ / 4;
        post_step_ = unity / post_len_;
        post_w_ = 0;
    }
    void seam_fade() {
        ++edits_;
        const u32 n = fade < length_ / 4 ? fade : length_ / 4;
        const u32 step = n ? unity / n : 0;
        for (u32 i = 0, w32 = 0; i < n; ++i, w32 += step) {
            const i32 w = static_cast<i32>(w32);
            mem[i] = scale(mem[i], w);
            mem[length_ - 1 - i] = scale(mem[length_ - 1 - i], w);
        }
    }

    // ---- Reading and writing the loop ----
    u32 read(u32 i) const {
        if (reversing_) {   // 004h: pairs below rev_done_ have swapped ends
            const u32 j = length_ - 1 - i;
            return mem[(i < j ? i : j) < rev_done_ ? i : j];
        }
        if (tent_active_ || committing_) {
            const u32 k = offset(i, tent_start_);
            if (k < tent_n_ && (tent_active_ || uncommitted(k))) return tent()[k];
        }
        if (swapping_) {
            const u32 d = offset(i, sess_start_);
            if (d < sess_written_ && d >= swapped_) return backup()[i];
        }
        return mem[i];
    }
    // Commit runs from the playhead onwards (or from the layer's start when the
    // playhead is past it), at 4096 frames a block, so it stays ahead of it.
    bool uncommitted(u32 k) const {
        const u32 c = k >= commit_from_ ? k - commit_from_ : k + tent_n_ - commit_from_;
        return c >= commit_k_;
    }

    u32 loop_frame(u32 in, u32 decay) {
        const bool running = play_gain_ || play_target() || flip_wait_;
        if (post_active_) {
            const i32 w = static_cast<i32>(post_w_);
            post_w_ += post_step_;
            mem[post_] = blend(mem[post_], in, w);
            if (++post_ == post_len_) post_active_ = false;
        }
        const u32 target = dub_target();
        if (!dub_gain_ && target && running) begin_layer();
        u32 heard = read(pos_);
        if (jump_left_) {
            heard = blend(heard, read(jump_from_), static_cast<i32>(jump_w_));
            jump_w_ += jump_step_;
            if (++jump_from_ == length_) jump_from_ = 0;
            --jump_left_;
        }
        if (dub_gain_ && running) write_layer(in, decay);
        dub_gain_ = toward(dub_gain_, running ? target : 0, step());
        if (!dub_gain_) sess_active_ = false;
        play_gain_ = toward(play_gain_, play_target(), step());
        if (running) { if (++pos_ == length_) pos_ = 0; }
        return heard;
    }
    static u32 step() { return (unity + fade - 1) / fade; }

    // The common case, playing or overdubbing with nothing in motion: the same
    // arithmetic as loop_frame without its per-frame checks.
    bool steady() const {
        if (jump_left_ || post_active_ || tent_active_ || committing_ || swapping_ || clear_pending_ || reversing_ || flip_wait_) return false;
        if (play_gain_ != unity || level_ != level_target || length_ < block) return false;
        if (mode_ == kPlay) return !dub_gain_;
        return mode_ == kDub && dub_gain_ == unity;
    }
    void steady_block(const u32* in, i32* acc, u32 decay) {
        const i32 g = static_cast<i32>((level_ * play_gain_) >> 15);
        const u32 sh = 15 - input_shift;
        u32 p = pos_;
        if (mode_ == kPlay) {
            for (u32 f = 0; f < block; ++f) {
                const u32 h = mem[p];
                if (++p == length_) p = 0;
                acc[2 * f] += (lo(h) * g) >> sh;
                acc[2 * f + 1] += (hi(h) * g) >> sh;
            }
            pos_ = p;
            return;
        }
        const i32 keep = static_cast<i32>(decay);   // dub_gain is unity: keep = decay
        u32* const back = backup();
        for (u32 f = 0; f < block; ++f) {
            const u32 old = mem[p];
            if (sess_active_ && !sess_written_) sess_start_ = p;
            if (sess_active_ && undo_valid_ && sess_written_ < length_ && offset(p, sess_start_) == sess_written_) {
                back[p] = old;
                ++sess_written_;
            }
            mem[p] = pack(limit::soft_i16(((lo(old) * keep) >> 15) + lo(in[f])),
                          limit::soft_i16(((hi(old) * keep) >> 15) + hi(in[f])));
            if (++p == length_) p = 0;
            acc[2 * f] += (lo(old) * g) >> sh;
            acc[2 * f + 1] += (hi(old) * g) >> sh;
        }
        pos_ = p;
    }

    void begin_layer() {
        if (dub_tentative_req_ && tentative_room()) {
            // Kept apart until the press proves to be a single one.
            tent_active_ = true;
            tent_start_ = pos_;
            tent_n_ = 0;
        } else {
            sess_active_ = true;
            undo_valid_ = undo_room();
            undone_ = false;
            sess_start_ = pos_;
            sess_written_ = 0;
        }
        dub_tentative_req_ = false;
    }
    void write_layer(u32 in, u32 decay) {
        const u32 old = read(pos_);
        const i32 keep = static_cast<i32>(unity - ((dub_gain_ * (unity - decay)) >> 15));
        const i32 g = static_cast<i32>(dub_gain_);
        const u32 mixed = pack(limit::soft_i16(((lo(old) * keep) >> 15) + ((lo(in) * g) >> 15)),
                               limit::soft_i16(((hi(old) * keep) >> 15) + ((hi(in) * g) >> 15)));
        // A layer starts at its first written frame (the fade-in begins a frame later).
        if (tent_active_ && !tent_n_) tent_start_ = pos_;
        if (sess_active_ && !sess_written_) sess_start_ = pos_;
        if (tent_active_) {
            const u32 k = offset(pos_, tent_start_);
            if (k == tent_n_ && tent_n_ < tent_cap()) ++tent_n_;
            if (k < tent_n_) { tent()[k] = mixed; return; }
            commit();  // a tentative layer longer than its room becomes a normal one
        }
        if (sess_active_ && undo_valid_ && sess_written_ < length_ && offset(pos_, sess_start_) == sess_written_) {
            backup()[pos_] = mem[pos_];
            ++sess_written_;
        }
        mem[pos_] = mixed;
    }

    void cancel_tentative() {
        ++edits_;
        tent_active_ = false;
        tent_n_ = 0;
        dub_gain_ = 0;
        sess_active_ = false;
    }
    // The tentative layer becomes the undo point's layer, copied in over a few blocks.
    void commit() {
        if (!tent_active_) return;
        tent_active_ = false;
        undo_valid_ = undo_room();
        undone_ = false;
        sess_start_ = tent_start_;
        sess_written_ = tent_n_;
        sess_active_ = dub_gain_ != 0;
        committing_ = true;
        commit_k_ = 0;
        const u32 at = offset(pos_, tent_start_);
        commit_from_ = at < tent_n_ ? at : 0;
        commit_step();
    }
    void commit_step() {
        for (u32 n = 0; n < commit_per_block && commit_k_ < tent_n_; ++n, ++commit_k_) {
            u32 k = commit_from_ + commit_k_;
            if (k >= tent_n_) k -= tent_n_;
            u32 p = tent_start_ + k;
            if (p >= length_) p -= length_;
            if (undo_valid_) backup()[p] = mem[p];
            mem[p] = tent()[k];
        }
        if (commit_k_ >= tent_n_) { committing_ = false; tent_n_ = 0; }
    }
    void toggle_undo() {
        if (!undo_valid_ || busy() || tent_active_) return;
        ++edits_;
        dub_gain_ = 0;
        sess_active_ = false;
        swapping_ = true;
        swapped_ = 0;
    }
    void swap_step() {
        for (u32 n = 0; n < swap_per_block && swapped_ < sess_written_; ++n, ++swapped_) {
            u32 p = sess_start_ + swapped_;
            if (p >= length_) p -= length_;
            const u32 v = mem[p];
            mem[p] = backup()[p];
            backup()[p] = v;
        }
        if (swapped_ >= sess_written_) { swapping_ = false; undone_ = !undone_; }
    }
    // 004h: the loop's frames swap ends (the undo copy too, and its range with them).
    void start_reverse() {
        ++edits_;
        rev_ = want_rev_;
        if (length_ < 2) return;
        if (undo_valid_) sess_start_ = (2 * length_ - sess_start_ - (sess_written_ < length_ ? sess_written_ : length_)) % length_;
        reversing_ = true;
        rev_done_ = 0;
    }
    void reverse_step() {
        const u32 mid = length_ / 2;
        u32* const b = undo_valid_ ? backup() : nullptr;
        for (u32 n = 0; n < reverse_per_block && rev_done_ < mid; ++n, ++rev_done_) {
            const u32 j = length_ - 1 - rev_done_;
            u32 v = mem[rev_done_]; mem[rev_done_] = mem[j]; mem[j] = v;
            if (b) { v = b[rev_done_]; b[rev_done_] = b[j]; b[j] = v; }
        }
        if (rev_done_ >= mid) { reversing_ = false; ++edits_; }
    }
    void clear() {
        if (state_ == kLoop) clear_pending_ = true;
        if (!play_gain_) clear_all();
    }
};

bool Slot::steady_enabled = true;

// M: the memory services (post, allocate, release, in_use, barrier, capacity, headroom).
template <class M> class Engine {
public:
    void ensure() {
        if (ready_) return;
        ready_ = true;
        settings_ = defaults();
        for (u32 s = 0; s < slots; ++s) slot_[s].init();
        dry_ = unity;
        prev_bar_ = ~0u;
        since_downbeat_ = 0x40000000u;
        now_ = 0;
        valid_from_ = 0;
        save_.phase = kSaveIdle;
        save_.snap = nullptr;
        save_queued_ = false;
        // 004e's set state starts zeroed with the engine (a static, as every engine is):
        // idle, no file, no block, no flip. Not set here, so process() stays 004d's.
        id_ = registered_ < 32 ? registered_++ : 31;
        registry_[id_] = this;
    }

    void prepare(const Settings& s, const opxy::Transport& t, const Button& b) {
        ensure();
        settings_ = s;
        const u32 sel = s.slot < slots ? s.slot : 0;
        // 004h: after a set's loops came in with their own length and level, the rows
        // the GUI still shows are not applied until they change (the GUI takes the
        // set's values from .loaded) or 5 s pass.
        const u32 snap = sel | s.bars << 2 | s.level_index << 7;
        if (rows_hold_ && snap != rows_snap_) rows_hold_ = 0;
        if (rows_hold_) --rows_hold_;
        else {
            slot_[sel].bars_setting = s.bars;
            slot_[sel].level_target = s.level;
            slot_[sel].level_index = s.level_index;
        }
        clock(t);
        receive();
        for (u32 i = 0; i < slots; ++i) { slot_[i].transport(clock_, s.rec_to_dub); slot_[i].direction(clock_); service(i); }
        button(b, sel);
        if (b.slot_cmd >> 2) slot_command(b.slot_cmd >> 2, b.slot_cmd & 3u);
        if (cmd_held_ && now_ - cmd_at_ > hold_frames + rate) cmd_held_ = 0;   // a release never came
        for (u32 i = 0; i < slots; ++i)
            slot_[i].tentative_check(clock_, (hold_armed_ && target_ == i) || (cmd_pressed_ && cmd_held_ == i + 1));
        // 004e: Metronome + minus (the command bit) saves the whole set the GUI's
        // request names; with no request on the card, the selected slot alone (003b).
        if (b.save) { flip_ = true; flip_bit_ = b.save_bit & 1u; flip_slot_ = sel; }
        watch();
        set_audio();
        save_audio();
        flush();
        flush_set();
    }

    void reset() {
        ensure();
        for (u32 i = 0; i < slots; ++i) slot_[i].reset();
        valid_from_ = now_;                 // the ring's history ends here
        since_downbeat_ = 0x40000000u;      // and no press can reach back past it
        hold_armed_ = press_open_ = false;
        cmd_held_ = 0;
        cmd_pressed_ = cmd_deferred_ = false;
    }

    void process(i32* stereo) {
        ensure();
        clock_.now = now_;
        clock_.valid_from = valid_from_;
        u32 in[block];
        for (u32 f = 0; f < block; ++f)
            in[f] = pack(sat16(stereo[2 * f] >> input_shift), sat16(stereo[2 * f + 1] >> input_shift));
        bool touch = dry_ != unity || settings_.dry != unity;
        for (u32 i = 0; i < slots; ++i) {
            slot_[i].background();
            slot_[i].catch_up(clock_, ring_);
            touch = touch || slot_[i].audible();
        }
        save_copy();   // before this block's overdub writes, so the copy stays ahead of them
        i32 acc[2 * block];
        for (u32 i = 0; i < 2 * block; ++i) acc[i] = 0;
        for (u32 i = 0; i < slots; ++i) {
            slot_[i].process(clock_, in, acc, settings_.decay);
            touch = touch || slot_[i].audible();   // a take that closed in this block
        }
        for (u32 f = 0; f < block; ++f) ring_[(now_ + f) & (ring_frames - 1)] = in[f];
        if (touch) {
            for (u32 f = 0; f < block; ++f) {
                dry_ = toward(dry_, settings_.dry, 32);
                stereo[2 * f] = out(dry(stereo[2 * f]) + acc[2 * f]);
                stereo[2 * f + 1] = out(dry(stereo[2 * f + 1]) + acc[2 * f + 1]);
            }
        }
        now_ += block;
        if (since_downbeat_ < 0x40000000u) since_downbeat_ += block;
        for (u32 i = 0; i < slots; ++i) { slot_[i].after_block(); service(i); }
        ++blocks_;
        flush();
    }

    // Observers for tests and the README's numbers.
    bool unloaded(u32 i) const { return (unloaded_mask_ & (1u << i)) != 0; }
    const Slot& slot(u32 i) const { return slot_[i]; }
    u32 held_bytes() const { return held_bytes_; }
    u32 now() const { return now_; }
    u32 bar_count() const { return clock_.bar_count; }
    bool job_pending() const { return job_pending_; }
    bool saving() const { return save_.phase != kSaveIdle || save_queued_ || flip_ || (set_.phase != kSetIdle && set_.op == kOpSave) ||
                                set_.phase == kSetRead || set_.phase == kSetSingle; }
    // 004e: loop sets.
    bool set_busy() const { return set_.phase != kSetIdle || flip_; }
    bool loading() const { return set_.phase != kSetIdle && set_.op == kOpLoad; }
    u32 set_phase() const { return set_.phase; }
    u32 handled_seq() const { return last_seq_; }
    bool dirty() const {
        for (u32 i = 0; i < slots; ++i) if (version_[i] != clean_[i] || xver_[i] != xclean_[i]) return true;
        return false;
    }
    const char* slot_file(u32 i) const { return slot_file_[i & 3]; }
    u32 slot_version(u32 i) const { return version_[i & 3]; }
    u32 file_version(u32 i) const { return file_version_[i & 3]; }
    u32 removed() const { return autosave_.removed; }   // 004f: WAVs the last cleanup removed
    u32 save_phase() const { return save_.phase; }
    u32 save_copied() const { return save_.copied; }
    u32 save_restarts_seen() const { return save_.restarts; }
    static const u32 save_copy_phase = 3;   // kSaveCopy, for tests
    // Debug observers (003c): the job's runs and its last allocation, and this block's clock.
    u32 dbg_jobs() const { return dbg_jobs_; }
    u32 dbg_alloc_ok() const { return dbg_alloc_ok_; }
    u32 dbg_alloc_fail() const { return dbg_alloc_fail_; }
    u32 dbg_alloc_bytes() const { return dbg_alloc_bytes_; }
    u32 dbg_budget() const { return dbg_budget_; }
    bool downbeat() const { return clock_.downbeat; }
    bool playing() const { return clock_.playing; }

    // The background job: frees given-back blocks, then answers each slot's request.
    static void job(u32 id) { registry_[id & 31]->work(); }

private:
    struct Mail {
        volatile u32 want_serial, want_frames, want_min, want_reserve;
        volatile u32 got_serial, got_frames, got_bytes;
        u32* volatile got;
        volatile bool got_undo;
    };
    static Engine* registry_[32];
    static u32 registered_;
    bool ready_;
    u32 id_;
    Settings settings_;
    Slot slot_[slots];
    u32 ring_[ring_frames];
    u32 dry_;
    // The bar grid.
    Clock clock_;
    bool prev_playing_;
    u32 prev_bar_, bar_count_, since_downbeat_, downbeat_frame_, downbeat_bar_;
    u32 now_, valid_from_, blocks_;
    // Button.
    u32 last_press_, target_;
    bool press_open_, hold_armed_;
    // Memory, shared with the job.
    Mail mail_[slots];
    u32 seen_[slots];
    u32 serial_;
    u32* volatile retired_[retire_slots];
    volatile u32 retired_bytes_[retire_slots];
    u32* deferred_[retire_slots];
    u32 deferred_bytes_[retire_slots];
    volatile u32 held_bytes_;
    volatile bool job_pending_;
    u32 job_posted_;
    volatile u32 dbg_jobs_, dbg_alloc_ok_, dbg_alloc_fail_, dbg_alloc_bytes_, dbg_budget_;
    // ---- Saving (003b). The audio side owns kWait and kCopy, the job the rest;
    // each hands over with a barrier, as the memory mail does.
    enum SavePhase { kSaveIdle, kSaveWait, kSaveAlloc, kSaveCopy, kSaveWrite, kSaveReport };
    struct Save {
        volatile u32 phase;
        u32 slot, bit, frames, bars, bpm_x10;
        bool was_recording;
        u32 copy_from, copied, edits, restarts;   // audio side
        u32* volatile snap;                       // the copy, from the pool (the job's)
        u32 step, number, written;                // the job's
        typename M::File* file;
        char path[96], message[32];
        // 004e: one slot of a set (no answer file of its own), its outcome and file name.
        bool set, ok, skip;
        u32 version;
        char name[name_bytes];
    };
    Save save_;
    bool save_queued_;
    u32 queued_slot_, queued_bit_;
    // ---- Loop sets (004e). The audio side owns kSetSave, kSetClear, kSetInstall and
    // kSetDone (and starts kSetRead); the job owns kSetRead, kSetManifest, kSetLoad and
    // kSetAnswer. Each hands over with a barrier, as the save does.
    enum SetPhase { kSetIdle, kSetRead, kSetSingle, kSetSave, kSetManifest, kSetClear, kSetLoad, kSetInstall, kSetAnswer, kSetDone,
                    kSetNotice, kSetHold };   // 004f: the job writes a progress note; the audio side
                                              // waits a second (the GUI reads it twice a second), then autosave_.after
    struct Set {
        volatile u32 phase;
        bool flip;                 // this read came on a command flip (always, since 004e's GUI repeats them)
        u32 bit, slot;             // its command bit, and the slot selected then
        u32 op, seq;
        char key[key_bytes];
        SetFile file;              // the set being saved, or the one being loaded
        // Saving: the slot whose save runs (slots: none), what is next, the outcome.
        u32 current, next;
        bool failed, saved_ok;
        char fail_text[32];
        u32 mark[slots];           // each slot's version when it went into the set
        u32 xmark[slots];          // 004h: and its settings' version
        // Loading.
        bool clearing, dropped, had, unreadable, kept, no_manifest;
        u32 entry, step, loaded, missing, bad, no_memory, skipped;
        typename M::File* file_handle;
        u32* p;
        u32 frames, bytes, read;
        bool undo;
        char text[32];
    };
    Set set_;
    // A recording deferred for lack of RAM is not a user-cleared slot.
    SetEntry unloaded_[slots];
    u32 unloaded_mask_;   // Audio snapshot after the worker hands back the set.
    volatile u32 last_seq_;        // the newest request handled (the job's)
    bool flip_;
    u32 flip_bit_, flip_slot_;
    // What each slot holds against the card: a version that moves with every change
    // to its loop, the version the open project last saved or loaded (clean), and
    // the WAV that version is in (so an unchanged loop is not written again).
    u32 version_[slots], clean_[slots], file_version_[slots];
    char slot_file_[slots][name_bytes];
    char held_key_[key_bytes];     // the set the loops came from or went to ("" none)
    u32 watch_len_[slots];
    bool watch_undo_[slots], watch_redo_[slots];
    // 004f: opening another project first saves the loops changed since the last save
    // to the project being left (its key comes with the load request), then loads.
    struct Autosave {
        char away[key_bytes], load_key[key_bytes];
        bool active, done, applied, noticed;
        u32 after, held;
        char notice[32], note[32];
        SetFile prior;     // the set on the card before a save, for the cleanup
        u32 removed;       // WAVs the last cleanup removed (observer)
    };
    Autosave autosave_;
    // 004g: the engine-page encoder held now (slots: none), whether its press was put
    // off (a muted loop: it plays on release, or a hold clears it) or pressed.
    u32 cmd_held_, cmd_at_;   // loop + 1 (0: none); zero-initialized, so no static constructor
    bool cmd_deferred_, cmd_pressed_;
    // 004h: each loop's length, level and direction choices (watched as the loop is),
    // their version and the version last saved or loaded; the rows' hold after a load.
    u32 watch_x_[slots], xver_[slots], xclean_[slots];
    u32 rows_hold_, rows_snap_;
    static u32 extras_word(const Slot& s) { return s.bars_setting | s.level_index << 5 | (s.reverse_wanted() ? 1u << 9 : 0u); }
    void hold_rows() {
        rows_hold_ = 5 * rate / block;
        rows_snap_ = settings_.slot | settings_.bars << 2 | settings_.level_index << 7;
    }

    i32 dry(i32 x) const {
        return dry_ >= unity ? x : opxy::q31::multiply(x, static_cast<i32>(dry_ << 16));
    }
    i32 out(i32 v) const {
        if (!settings_.limit) return v;
        const i32 top = (1 << 26) - 1;
        const i32 c = v > top ? top : v < -top ? -top : v;
        return limit::soft_q27(c * 32) >> 5;
    }

    void clock(const opxy::Transport& t) {
        const u32 bar = t.ticks96 / ticks_per_bar, within = t.ticks96 % ticks_per_bar;
        const bool started = t.playing && !prev_playing_;
        const bool stopped = !t.playing && prev_playing_;
        bool downbeat = false;
        if (t.playing) {
            // Count every bar line passed, even across a gap in the callbacks; only a
            // line crossed within the last few ticks is a downbeat to align to.
            if (started) {
                bar_count_ = 0;
                downbeat = within < 4;
            } else if (bar != prev_bar_) {
                bar_count_ += bar > prev_bar_ ? bar - prev_bar_ : 1;
                downbeat = within < 4;
            }
            prev_bar_ = bar;
        } else prev_bar_ = ~0u;
        prev_playing_ = t.playing;
        if (downbeat) { since_downbeat_ = 0; downbeat_frame_ = now_; downbeat_bar_ = bar_count_; }
        clock_.playing = t.playing;
        clock_.started = started;
        clock_.stopped = stopped;
        clock_.downbeat = downbeat;
        clock_.bpm_x10 = t.bpm_x10;
        clock_.bar_count = bar_count_;
        clock_.downbeat_bar = downbeat_bar_;
        clock_.since_downbeat = since_downbeat_;
        clock_.now = now_;
        clock_.downbeat_frame = downbeat_frame_;
        clock_.valid_from = valid_from_;
    }

    // ---- Button: press, double press (stop), hold 2 s (clear or undo/redo) ----
    void button(const Button& b, u32 sel) {
        if (b.presses) {
            if (press_open_ && target_ == sel && now_ - last_press_ <= double_window) {
                press_open_ = hold_armed_ = false;
                slot_[sel].double_press(clock_);
            } else {
                target_ = sel;
                press_open_ = hold_armed_ = true;
                last_press_ = now_;
                slot_[sel].press(clock_, settings_.rec_to_dub);
            }
            service(sel);
        }
        if (hold_armed_ && !b.held) hold_armed_ = false;
        if (hold_armed_ && now_ - last_press_ >= hold_frames) {
            hold_armed_ = false;
            slot_[target_].hold(clock_);
            service(target_);
        }
        if (press_open_ && now_ - last_press_ > double_window) press_open_ = false;
    }

    // 004g: encoder n on the Looper screen's engine page is loop n's own button. Down
    // is the Aux 5 button's press aimed at loop n (a second within the double-press
    // window mutes, as there), except on a muted loop, which waits: released, it plays;
    // held 2 s (the GUI counts), it is cleared, without playing first. Hold on a loop
    // the press reached is the button's hold (undo/redo). Mute (Shift + press) mutes a
    // playing or overdubbing loop and unmutes a muted one; other states ignore it.
    void slot_command(u32 op, u32 n) {
        n &= 3u;
        Slot& s = slot_[n];
        const bool muted = s.state() == Slot::kLoop && !s.will_play();
        switch (op) {
        case kSlotDown:
            cmd_held_ = n + 1;
            cmd_at_ = now_;
            cmd_deferred_ = cmd_pressed_ = false;
            hold_armed_ = false;
            if (muted) { cmd_deferred_ = true; press_open_ = false; return; }
            if (press_open_ && target_ == n && now_ - last_press_ <= double_window) {
                press_open_ = false;
                s.double_press(clock_);
            } else {
                target_ = n;
                press_open_ = true;
                last_press_ = now_;
                s.press(clock_, settings_.rec_to_dub);
                cmd_pressed_ = true;
            }
            service(n);
            return;
        case kSlotUp:
            if (cmd_held_ != n + 1) return;
            cmd_held_ = 0;
            if (cmd_deferred_ && muted) { s.press(clock_, settings_.rec_to_dub); service(n); }
            cmd_deferred_ = cmd_pressed_ = false;
            return;
        case kSlotHold:
            if (cmd_held_ != n + 1) return;
            cmd_held_ = 0;
            if (cmd_deferred_) { if (muted) { s.discard(); service(n); } }
            else if (cmd_pressed_) { s.hold(clock_); service(n); }
            cmd_deferred_ = cmd_pressed_ = false;
            return;
        case kSlotFwd:
        case kSlotRev:   // 004h: E3 (a loop yet to be recorded keeps it for its take)
            s.set_reverse(op == kSlotRev);
            return;
        case kSlotMute:
            if (s.state() != Slot::kLoop) return;
            press_open_ = false;
            if (muted) s.press(clock_, settings_.rec_to_dub);
            else {
                if (s.mode() == Slot::kDub) s.press(clock_, settings_.rec_to_dub);   // the overdub ends as a press ends it
                s.double_press(clock_);
            }
            service(n);
            return;
        default: return;
        }
    }

    // ---- Memory (audio side) ----
    void receive() {
        for (u32 i = 0; i < slots; ++i) {
            Mail& m = mail_[i];
            const u32 got = m.got_serial;
            if (got == seen_[i]) continue;
            M::barrier();
            seen_[i] = got;
            u32* p = m.got;
            Slot& s = slot_[i];
            if (s.want_serial == got && s.needs_memory()) s.adopt(p, m.got_frames, m.got_bytes, m.got_undo);
            else if (p) retire(p, m.got_bytes);
            service(i);
        }
    }
    void service(u32 i) {
        Slot& s = slot_[i];
        if (s.drop) { retire(s.drop, s.drop_bytes); s.drop = nullptr; s.drop_bytes = 0; }
        if (s.request_frames) {
            Mail& m = mail_[i];
            const u32 serial = ++serial_ ? serial_ : ++serial_;
            m.want_frames = s.request_frames;
            m.want_min = s.request_min;
            // Undo memory only while the other empty slots could still take as long a loop.
            u32 others = 0;
            for (u32 j = 0; j < slots; ++j) others += j != i && !slot_[j].mem ? 1 : 0;
            m.want_reserve = others * s.request_frames * 4;
            M::barrier();
            m.want_serial = serial;
            s.want_serial = serial;
            s.request_frames = s.request_min = 0;
        }
    }
    void retire(u32* p, u32 bytes) {
        for (u32 i = 0; i < retire_slots; ++i)
            if (!deferred_[i]) { deferred_[i] = p; deferred_bytes_[i] = bytes; return; }
    }
    void flush() {
        bool work = false;
        for (u32 i = 0; i < retire_slots; ++i) {
            if (!deferred_[i]) continue;
            for (u32 j = 0; j < retire_slots; ++j) {
                if (retired_[j]) continue;
                retired_bytes_[j] = deferred_bytes_[i];
                M::barrier();
                retired_[j] = deferred_[i];
                deferred_[i] = nullptr;
                break;
            }
        }
        for (u32 j = 0; j < retire_slots && !work; ++j) work = retired_[j] != nullptr;
        for (u32 i = 0; i < slots && !work; ++i) work = mail_[i].want_serial != mail_[i].got_serial;
        const u32 phase = save_.phase;
        work = work || phase == kSaveAlloc || phase == kSaveWrite || phase == kSaveReport;
        if (!work) return;
        if (job_pending_ && blocks_ - job_posted_ < repost_blocks) return;
        job_pending_ = true;
        job_posted_ = blocks_;
        M::barrier();
        M::post(&Engine::job, id_);
    }

    // ---- Memory (the job, on stock's background worker) ----
    u32 budget() const {
        const u32 used = M::in_use();
        const u32 pool = used + M::headroom >= M::capacity ? 0 : M::capacity - M::headroom - used;
        const u32 own = held_bytes_ >= arena_cap ? 0 : arena_cap - held_bytes_;
        return pool < own ? pool : own;
    }
    void work() {
        M::barrier();
        dbg_jobs_ = dbg_jobs_ + 1;
        for (u32 j = 0; j < retire_slots; ++j) {
            u32* p = retired_[j];
            if (!p) continue;
            M::release(p);
            held_bytes_ = held_bytes_ - retired_bytes_[j];
            M::barrier();
            retired_[j] = nullptr;
        }
        for (u32 i = 0; i < slots; ++i) {
            Mail& m = mail_[i];
            const u32 serial = m.want_serial;
            if (serial == m.got_serial) continue;
            M::barrier();
            const u32 frames = m.want_frames, least = m.want_min, reserve = m.want_reserve;
            u32* p = nullptr;
            u32 got = 0, bytes = 0;
            bool undo = false;
            const u32 tent = frames < tentative_frames ? frames : tentative_frames;
            const u32 full = (2 * frames + tent) * 4;
            if (full + reserve <= budget()) {
                p = static_cast<u32*>(M::allocate(full));
                if (p) { got = frames; bytes = full; undo = true; }
            }
            const u32 scratch = (frames + tent) * 4;
            if (!p && scratch + reserve <= budget()) {
                p = static_cast<u32*>(M::allocate(scratch));
                if (p) { got = frames; bytes = scratch; }
            }
            for (u32 f = frames; !p && f && f >= least; f = f / 2 + 1) {
                if (f * 4 <= budget()) {
                    p = static_cast<u32*>(M::allocate(f * 4));
                    if (p) { got = f; bytes = f * 4; }
                }
                if (f <= 2) break;
            }
            if (p) held_bytes_ = held_bytes_ + bytes;
            dbg_budget_ = budget();
            dbg_alloc_bytes_ = p ? bytes : full;
            if (p) dbg_alloc_ok_ = dbg_alloc_ok_ + 1;
            else dbg_alloc_fail_ = dbg_alloc_fail_ + 1;
            m.got = p;
            m.got_frames = got;
            m.got_bytes = bytes;
            m.got_undo = undo;
            M::barrier();
            m.got_serial = serial;
        }
        save_job();
        set_job();
        M::barrier();
        job_pending_ = false;
    }

    // ---- Saving (003b), audio side ----
    void ask_save(u32 slot, u32 bit) {
        if (save_.phase != kSaveIdle) {   // one at a time: the newest waits
            save_queued_ = true; queued_slot_ = slot; queued_bit_ = bit;
            return;
        }
        start_save(slot, bit);
    }
    void start_save(u32 slot, u32 bit) {
        save_.slot = slot < slots ? slot : 0;
        save_.bit = bit & 1u;
        save_.was_recording = slot_[save_.slot].state() == Slot::kRecording;
        save_.snap = nullptr;
        save_.file = nullptr;
        save_.number = 0;
        save_.message[0] = 0;
        save_.set = save_.ok = save_.skip = false;
        save_.version = version_[save_.slot];
        save_.name[0] = 0;
        save_.phase = kSaveWait;
    }
    void say(const char* a, u32 slot_number = 0, const char* b = nullptr) {
        u32 n = append(save_.message, sizeof save_.message, 0, a);
        if (slot_number) n = append_number(save_.message, sizeof save_.message, n, slot_number);
        append(save_.message, sizeof save_.message, n, b);
    }
    // Hands the save to the job for its answer (and to free the copy, if any).
    void report() {
        M::barrier();
        save_.phase = kSaveReport;
    }
    void save_audio() {
        if (save_.phase == kSaveIdle && save_queued_) {
            save_queued_ = false;
            start_save(queued_slot_, queued_bit_);
        }
        if (save_.phase != kSaveWait) return;
        const Slot& s = slot_[save_.slot];
        if (s.state() == Slot::kRecording) { save_.was_recording = true; return; }   // after the take
        if (s.state() != Slot::kLoop) {
            if (save_.was_recording) say("loop ", save_.slot + 1, ": take dropped");
            else say("loop ", save_.slot + 1, " is empty");
            save_.skip = true;   // 004e: in a set, an empty slot is left out, not a failure
            report();
            return;
        }
        if (!s.settled()) return;   // a seam or a tentative overdub: a few blocks
        save_.frames = s.length();
        save_.bars = s.name_bars();
        save_.bpm_x10 = s.loop_bpm_x10();
        save_.copied = 0;
        save_.restarts = 0;
        // 004e: the loop's version now; the copy starts at or after it, so a change it
        // misses always shows as a newer version (never the other way round).
        save_.version = version_[save_.slot];
        M::barrier();
        save_.phase = kSaveAlloc;
    }
    // In the block, before the loops write: copy from the playhead on, many
    // times faster than it moves, so no overdub lands in a part not yet copied.
    void save_copy() {
        if (save_.phase != kSaveCopy) return;
        const Slot& s = slot_[save_.slot];
        if (s.state() != Slot::kLoop || s.length() != save_.frames) {
            say("loop ", save_.slot + 1, " cleared, not saved");
            report();
            return;
        }
        if (!save_.copied || s.edits() != save_.edits) {
            if (save_.copied && ++save_.restarts > save_restarts) {
                say("loop ", save_.slot + 1, " kept changing");
                report();
                return;
            }
            save_.copy_from = s.position() < save_.frames ? s.position() : 0;
            save_.edits = s.edits();
            save_.copied = 0;
        }
        const u32 most = s.busy() || s.tentative() ? save_copy_busy : save_copy_plain;
        const u32 left = save_.frames - save_.copied;
        const u32 n = left < most ? left : most;
        u32 from = save_.copy_from + save_.copied;
        if (from >= save_.frames) from -= save_.frames;
        s.copy(save_.snap, from, n);
        save_.copied += n;
        if (save_.copied == save_.frames) {
            save_.step = 0;
            M::barrier();
            save_.phase = kSaveWrite;
        }
    }

    // ---- Saving (003b), the job: memory, the file, the answer ----
    void save_fail(const char* why) {
        if (save_.file) { M::file_close(save_.file); save_.file = nullptr; }
        M::remove_file(save_temporary);
        say("loop ", save_.slot + 1, why);
        save_.phase = kSaveReport;
    }
    void save_job() {
        const u32 phase = save_.phase;
        M::barrier();
        if (phase == kSaveAlloc) {
            const u32 bytes = save_.frames * 4u;
            const u32 used = M::in_use();
            u32* p = nullptr;
            if (bytes && used + bytes + M::headroom <= M::capacity) p = static_cast<u32*>(M::allocate(bytes));
            if (!p) { say("no memory to save loop ", save_.slot + 1); save_.phase = kSaveReport; return; }
            save_.snap = p;
            M::barrier();
            save_.phase = kSaveCopy;
            return;
        }
        if (phase == kSaveWrite) { save_write(); return; }
        if (phase == kSaveReport) {
            if (save_.snap) { M::release(save_.snap); save_.snap = nullptr; }
            if (save_.set) {   // 004e: the set collects it
                M::barrier();
                save_.phase = kSaveIdle;
                return;
            }
            write_result(save_.bit, save_.message);
            M::barrier();
            save_.phase = kSaveIdle;
        }
    }
    void save_write() {
        if (save_.step == 0) {   // the first free number for this name
            u32 n = 0;
            for (; n < save_probes; ++n) {
                if (++save_.number > save_numbers) { save_fail(" not saved: no file name"); return; }
                u32 k = append(save_.path, sizeof save_.path, 0, save_folder);
                char prefix[20];
                if (save_.set) key_name(set_.key, prefix, sizeof prefix);
                else append(prefix, sizeof prefix, 0, "loop");
                save_name(save_.path + k, sizeof save_.path - k, save_.slot, save_.bars, save_.bpm_x10, save_.number, prefix);
                if (!M::file_exists(save_.path)) break;
            }
            if (n == save_probes) return;   // more names next step
            save_.step = 1;
            return;
        }
        if (save_.step == 1) {
            unsigned char h[wav_header_bytes];
            wav_header(h, save_.frames);
            save_.file = M::file_open(save_temporary, "wb");
            if (!save_.file || M::file_write(h, 1, wav_header_bytes, save_.file) != wav_header_bytes) {
                save_fail(save_.file ? " not saved: card full?" : " not saved: can't write");
                return;
            }
            save_.written = 0;
            save_.step = 2;
            return;
        }
        if (save_.written < save_.frames) {
            const u32 left = save_.frames - save_.written;
            const u32 n = left < save_chunk_frames ? left : save_chunk_frames;
            if (M::file_write(save_.snap + save_.written, 4, n, save_.file) != n) { save_fail(" not saved: card full?"); return; }
            save_.written += n;
            return;
        }
        const bool closed = M::file_close(save_.file);
        save_.file = nullptr;
        if (!closed) { save_fail(" not saved: card full?"); return; }
        // Never over a file already there: the name was free, and rename refuses one that is.
        if (M::file_exists(save_.path) || !M::rename_file(save_temporary, save_.path)) {
            M::remove_file(save_temporary);
            say("loop ", save_.slot + 1, " not saved: name taken");
            save_.phase = kSaveReport;
            return;
        }
        // "saved loop-2-4bars-120bpm-003", or shorter if that doesn't fit the popup.
        const char* name = save_.path + (sizeof save_folder - 1);
        save_.ok = true;
        append(save_.name, sizeof save_.name, 0, name);
        u32 len = 0;
        while (name[len] && name[len] != '.') ++len;
        if (6 + len <= 31) {
            u32 n = append(save_.message, sizeof save_.message, 0, "saved ");
            for (u32 i = 0; i < len && n + 1 < sizeof save_.message; ++i) save_.message[n++] = name[i];
            save_.message[n] = 0;
        } else {
            u32 n = append(save_.message, sizeof save_.message, 0, "saved loop ");
            n = append_number(save_.message, sizeof save_.message, n, save_.slot + 1);
            n = append(save_.message, sizeof save_.message, n, ", no. ");
            append_number(save_.message, sizeof save_.message, n, save_.number, 3);
        }
        save_.phase = kSaveReport;
    }

    // ---- Loop sets (004e), audio side ----
    // The job for a set's card work, posted from prepare only (process() and its
    // flush() are 004d's, instruction for instruction); the same job and repost rule.
    void flush_set() {
        const u32 sp = set_.phase;
        if (sp != kSetRead && sp != kSetManifest && sp != kSetLoad && sp != kSetAnswer && sp != kSetNotice) return;
        if (job_pending_ && blocks_ - job_posted_ < repost_blocks) return;
        job_pending_ = true;
        job_posted_ = blocks_;
        M::barrier();
        M::post(&Engine::job, id_);
    }
    // Every block: a slot's loop changed if it records, overdubs, changes length
    // (a take closed, a clear) or undoes or redoes.
    void watch() {
        for (u32 i = 0; i < slots; ++i) {
            const Slot& s = slot_[i];
            const bool change = s.state() == Slot::kRecording || (s.state() == Slot::kLoop && s.mode() == Slot::kDub) ||
                                s.length() != watch_len_[i] || s.undo_available() != watch_undo_[i] ||
                                s.redo_available() != watch_redo_[i];
            if (change) ++version_[i];
            const u32 x = extras_word(s);   // 004h: a recorded loop's settings
            if (s.state() == Slot::kLoop && x != watch_x_[i]) ++xver_[i];
            watch_x_[i] = x;
            watch_len_[i] = s.length();
            watch_undo_[i] = s.undo_available();
            watch_redo_[i] = s.redo_available();
        }
    }
    void set_to(u32 phase) { M::barrier(); set_.phase = phase; }
    void set_audio() {
        if (set_.phase == kSetIdle) {
            // Each flip of the command bit reads .request (after a single save still running).
            if (flip_ && save_.phase == kSaveIdle && !save_queued_) {
                flip_ = false;
                set_.flip = true; set_.bit = flip_bit_; set_.slot = flip_slot_;
                set_.op = kOpNone;
                set_to(kSetRead);
            }
            return;
        }
        switch (set_.phase) {
        case kSetSingle:   // no set asked for: Metronome + minus saves the selected slot (003b)
            set_.phase = kSetIdle;
            ask_save(set_.slot, set_.bit);
            return;
        case kSetSave: set_save(); return;
        case kSetClear: set_clear(); return;
        case kSetInstall: set_install(); return;
        case kSetDone: set_done(); return;
        case kSetHold:
            if (++autosave_.held >= notice_blocks) set_to(autosave_.after);
            return;
        default: return;
        }
    }
    void set_begin_save() {
        set_.current = slots;
        set_.next = 0;
        set_.failed = set_.saved_ok = false;
        set_.fail_text[0] = 0;
        set_.file.magic = set_magic;
        set_.file.version = set_version;
        set_.file.count = 0;
        for (u32 i = 0; i < slots; ++i) {
            SetEntry& e = set_.file.e[i];
            e.used = e.slot = e.frames = e.bars = e.bpm_x10 = e.play = 0;
            for (u32 k = 0; k < name_bytes; ++k) e.name[k] = 0;
        }
    }
    void set_entry(u32 i, const char* name) {
        const Slot& s = slot_[i];
        SetEntry& e = set_.file.e[set_.file.count++];
        e.used = 1; e.slot = i;
        e.frames = s.length(); e.bars = s.loop_bars(); e.bpm_x10 = s.loop_bpm_x10();
        e.play = s.will_play() ? 1u : 0u;
        append(e.name, name_bytes, 0, name);
        const Extras x = {s.reverse_wanted(), s.half(), bars_index(s.bars_setting), s.level_index & 15u};
        put_extras(e, x);
        set_.xmark[i] = xver_[i];
    }
    // One slot after another through the 003b save (copy in the block, WAV on the
    // worker); a loop unchanged since its file was written keeps that file.
    void set_save() {
        if (save_.phase != kSaveIdle) return;
        if (set_.current < slots) {
            const u32 i = set_.current;
            set_.current = slots;
            if (save_.ok && slot_[i].state() == Slot::kLoop && slot_[i].length() == save_.frames) {
                set_entry(i, save_.name);
                append(slot_file_[i], name_bytes, 0, save_.name);
                file_version_[i] = save_.version;
                set_.mark[i] = save_.version;
            } else if (save_.skip || slot_[i].state() != Slot::kLoop) {
                set_.mark[i] = version_[i];   // empty, or emptied meanwhile: left out
                set_.xmark[i] = xver_[i];
            } else {
                if (!set_.failed) append(set_.fail_text, sizeof set_.fail_text, 0, save_.ok ? "loop changed, save again" : save_.message);
                set_.failed = true;
            }
        }
        while (set_.next < slots) {
            const u32 i = set_.next++;
            const Slot& s = slot_[i];
            if (s.state() == Slot::kEmpty || s.state() == Slot::kArmed) { set_.mark[i] = version_[i]; set_.xmark[i] = xver_[i]; continue; }
            if (s.state() == Slot::kLoop && slot_file_[i][0] && file_version_[i] == version_[i]) {
                set_entry(i, slot_file_[i]);
                set_.mark[i] = version_[i];
                continue;
            }
            start_save(i, set_.bit);
            save_.set = true;
            set_.current = i;
            return;
        }
        set_to(kSetManifest);
    }
    void set_clear() {
        if (!set_.clearing) {
            set_.dropped = false; set_.had = false; set_.kept = false;
            // The project already open, opened again (or stock reloading its workspace):
            // the loops stay as they are, saved or not. An empty looper loads.
            bool any = false, changed = false;
            for (u32 i = 0; i < slots; ++i) {
                any = any || slot_[i].state() != Slot::kEmpty;
                changed = changed || (slot_[i].state() == Slot::kLoop && (version_[i] != clean_[i] || xver_[i] != xclean_[i]));
            }
            if (!autosave_.done) {
                const bool again = set_.key[0] && reopening();
                // 004f: loops changed since the last save go to the project being left first.
                if (changed && !again && autosave_.away[0]) {
                    append(autosave_.load_key, key_bytes, 0, set_.key);
                    append(set_.key, key_bytes, 0, autosave_.away);
                    autosave_.active = true;
                    set_begin_save();
                    notice("saving loops", kSetSave);
                    return;
                }
                if (!(any && again) && !autosave_.noticed && set_.file.count && !set_.unreadable) {
                    notice("loading loops", kSetClear);
                    return;
                }
            } else if (!autosave_.applied) {
                autosave_.applied = true;
                if (set_.saved_ok) for (u32 i = 0; i < slots; ++i) { clean_[i] = set_.mark[i]; xclean_[i] = set_.xmark[i]; }
            }
            set_.clearing = true;
            if (any && !autosave_.done && set_.key[0] && reopening()) {
                set_.kept = true;
                set_.file.count = 0;
                set_.unreadable = false;
                set_.entry = set_.step = 0;
                set_to(kSetLoad);
                return;
            }
            const bool unsaved = dirty();
            for (u32 i = 0; i < slots; ++i) {
                Slot& s = slot_[i];
                if (s.state() == Slot::kLoop && unsaved) set_.dropped = true;
                if (s.state() != Slot::kEmpty) { set_.had = true; s.discard(); service(i); }
                slot_file_[i][0] = 0;
            }
            if (hold_armed_) hold_armed_ = false;
        }
        // Every loop faded out and its memory given back before the new ones take it.
        for (u32 i = 0; i < slots; ++i) if (slot_[i].clear_pending() || slot_[i].drop) return;
        for (u32 i = 0; i < retire_slots; ++i) if (deferred_[i] || retired_[i]) return;
        for (u32 i = 0; i < slots; ++i) unloaded_[i].used = 0;
        set_.entry = set_.step = 0;
        set_to(kSetLoad);
    }
    void set_install() {
        const SetEntry& e = set_.file.e[set_.entry];
        const u32 i = e.slot & 3u;
        Slot& s = slot_[i];
        if (s.state() != Slot::kEmpty || s.mem) {   // recorded into meanwhile: that wins
            retire(set_.p, set_.bytes);
            ++set_.skipped;
        } else {
            const Extras x = get_extras(e);   // 004h (none in a 004e-004g set: forward, the rows as they are)
            s.install(clock_, set_.p, set_.frames, set_.bytes, set_.undo, e.bars, e.bpm_x10, e.play != 0, x.half, x.reverse);
            if (x.bars_index < 6) s.bars_setting = bars_of_index(x.bars_index);
            if (x.level_index < 16) { s.level_index = x.level_index; s.level_target = level_steps[x.level_index]; }
            hold_rows();
            watch_x_[i] = extras_word(s);
            append(slot_file_[i], name_bytes, 0, e.name);
            watch_len_[i] = s.length();
            watch_undo_[i] = s.undo_available();
            watch_redo_[i] = s.redo_available();
            file_version_[i] = version_[i];
            ++set_.loaded;
        }
        set_.p = nullptr;
        ++set_.entry;
        set_.step = 0;
        set_to(kSetLoad);
    }
    bool reopening() const {
        // Save As can change the owner without running an audio command.
        return same_key(set_.key, autosave_.away[0] ? autosave_.away : held_key_);
    }
    static bool same_key(const char* a, const char* b) {
        u32 i = 0;
        for (; i < key_bytes && a[i] && a[i] == b[i]; ++i) {}
        return i == key_bytes || a[i] == b[i];
    }
    void notice(const char* text, u32 after) {
        autosave_.noticed = true;
        autosave_.notice[0] = 0;
        append(autosave_.notice, sizeof autosave_.notice, 0, text);
        autosave_.after = after;
        set_to(kSetNotice);
    }
    void set_done() {
        unloaded_mask_ = 0;
        for (u32 i = 0; i < slots; ++i)
            if (unloaded_[i].used) unloaded_mask_ |= 1u << i;
        if (set_.op == kOpLoad) hold_rows();   // 004h: until the GUI has the loops' rows
        if (set_.op == kOpLoad && !set_.kept) {
            for (u32 i = 0; i < slots; ++i) { clean_[i] = version_[i]; xclean_[i] = xver_[i]; }
            append(held_key_, key_bytes, 0, set_.key);
        }
        if (set_.op == kOpSave && set_.saved_ok) {
            for (u32 i = 0; i < slots; ++i) { clean_[i] = set_.mark[i]; xclean_[i] = set_.xmark[i]; }
            append(held_key_, key_bytes, 0, set_.key);
        }
        set_.op = kOpNone;
        set_.phase = kSetIdle;
    }

    // ---- Loop sets (004e), the job ----
    void set_job() {
        const u32 phase = set_.phase;
        M::barrier();
        if (phase == kSetRead) set_read();
        else if (phase == kSetManifest) set_manifest();
        else if (phase == kSetLoad) set_load();
        else if (phase == kSetAnswer) set_answer();
        else if (phase == kSetNotice) set_notice();
    }
    void write_result(u32 bit, const char* text) {
        char path[64];
        result_path(path, sizeof path, bit);
        typename M::File* f = M::file_open(result_temporary, "wb");
        u32 n = 0;
        while (text[n]) ++n;
        bool ok = f && M::file_write(text, 1, n, f) == n;
        if (f && !M::file_close(f)) ok = false;
        if (ok) { M::remove_file(path); ok = M::rename_file(result_temporary, path); }   // our own answer file
        if (!ok) M::remove_file(result_temporary);
    }
    void set_read() {
        Request r;
        u32 n = 0;
        if (typename M::File* f = M::file_open(request_file, "rb")) { n = M::file_read(&r, 1, sizeof r, f); M::file_close(f); }
        bool valid = n == sizeof r && r.magic == request_magic && sealed(r) && (r.op == kOpSave || r.op == kOpLoad);
        if (valid) { r.key[key_bytes - 1] = 0; valid = !r.key[0] || key_ok(r.key); }
        if (valid && r.op == kOpLoad && r.seq != last_seq_) {
            last_seq_ = r.seq;
            set_.op = kOpLoad;
            set_.seq = r.seq;
            append(set_.key, key_bytes, 0, r.key);
            r.away[key_bytes - 1] = 0;
            append(autosave_.away, key_bytes, 0, key_ok(r.away) ? r.away : "");
            autosave_.active = autosave_.done = autosave_.applied = autosave_.noticed = false;
            autosave_.note[0] = 0;
            read_set();
            set_.clearing = false;
            set_.loaded = set_.missing = set_.bad = set_.no_memory = set_.skipped = 0;
            set_.p = nullptr; set_.file_handle = nullptr;
            set_to(kSetClear);
            return;
        }
        if (valid && r.op == kOpSave && r.key[0]) {
            last_seq_ = r.seq;
            set_.op = kOpSave;
            set_.seq = r.seq;
            append(set_.key, key_bytes, 0, r.key);
            // A file a loop came from that was deleted (on a Mac) is written again.
            for (u32 i = 0; i < slots; ++i) {
                if (!slot_file_[i][0]) continue;
                char path[96];
                append(path, sizeof path, append(path, sizeof path, 0, save_folder), slot_file_[i]);
                if (!M::file_exists(path)) slot_file_[i][0] = 0;
            }
            set_begin_save();
            set_to(kSetSave);
            return;
        }
        // A load already handled (the GUI repeats its flip until answered): nothing to do.
        // No request at all: Metronome + minus saves the selected slot alone (003b).
        set_.op = kOpNone;
        set_to(valid ? kSetIdle : kSetSingle);
    }
    // sets/<key>.set into set_.file: none (count 0) when missing, unreadable when bad.
    void read_set() {
        set_.no_manifest = false;
        set_.unreadable = false;
        set_.file.count = 0;
        if (!set_.key[0]) return;
        char path[96];
        set_path(path, sizeof path, set_.key);
        if (!recover_metadata<M>(path)) { set_.unreadable = true; return; }
        typename M::File* f = M::file_open(path, "rb");
        if (!f) { set_.no_manifest = true; return; }
        SetFile& s = set_.file;
        const u32 n = M::file_read(&s, 1, sizeof s, f);
        M::file_close(f);
        bool ok = n == sizeof s && s.magic == set_magic && s.version == set_version && s.count <= slots && sealed(s);
        u32 seen = 0;
        for (u32 i = 0; ok && i < s.count; ++i) {
            SetEntry& e = s.e[i];
            e.name[name_bytes - 1] = 0;
            ok = e.used == 1 && e.slot < slots && !(seen >> e.slot & 1u) && e.frames && e.frames <= max_take &&
                 e.bars && e.bars <= 16 && name_ok(e.name);
            seen |= 1u << (e.slot & 3u);
        }
        if (!ok) { s.count = 0; set_.unreadable = true; }
    }
    void set_manifest() {
        char text[32];
        text[0] = 0;
        bool wrote = false, full = false;
        if (set_.failed) append(text, sizeof text, 0, set_.fail_text);   // the set on the card stays as it was
        else {
            // Keep the original WAV reference across manual saves and autosaves.
            // Each slot contributes either its current recording or its deferred entry.
            const u32 active_count = set_.file.count;
            u32 recorded = 0;
            for (u32 i = 0; i < set_.file.count; ++i) recorded |= 1u << set_.file.e[i].slot;
            for (u32 i = 0; i < slots; ++i)
                if (unloaded_[i].used && !(recorded & (1u << i)))
                    set_.file.e[set_.file.count++] = unloaded_[i];
            seal(set_.file);
            char path[96];
            set_path(path, sizeof path, set_.key);
            const bool had_prior = read_set_file(path, autosave_.prior);
            typename M::File* f = M::file_open(set_temporary, "wb");
            bool ok = f && M::file_write(&set_.file, 1, sizeof set_.file, f) == sizeof set_.file;
            if (f && !M::file_close(f)) ok = false;
            if (ok) ok = replace_metadata<M>(set_temporary, path);
            if (!ok) M::remove_file(set_temporary);
            set_.saved_ok = ok;
            wrote = ok;
            full = !ok && f;
            // 004f: only now, with the new set in place, the versions it replaced go.
            autosave_.removed = 0;
            if (ok && had_prior) cleanup(autosave_.prior, set_.file);
            if (ok) for (u32 i = 0; i < slots; ++i)
                if (recorded & (1u << i)) unloaded_[i].used = 0;
            const u32 count = set_.file.count;
            if (!ok) append(text, sizeof text, 0, f ? "loops not saved: card full?" : "loops not saved: can't write");
            else if (count > active_count) {
                u32 k = append(text, sizeof text, 0, "saved ");
                k = append_number(text, sizeof text, k, active_count);
                k = append(text, sizeof text, k, ", kept ");
                append_number(text, sizeof text, k, count - active_count);
            }
            else if (!count) append(text, sizeof text, 0, "saved: no loops");
            else {
                u32 k = append(text, sizeof text, 0, "saved ");
                k = append_number(text, sizeof text, k, count);
                append(text, sizeof text, k, count == 1 ? " loop" : " loops");
            }
        }
        if (autosave_.active) {   // 004f: on to the load the autosave came before
            char* t = autosave_.note;
            t[0] = 0;
            if (wrote) append(t, sizeof autosave_.note, 0, text);
            else {
                const bool card = full || contains(text, "full");
                append(t, sizeof autosave_.note, 0, card ? "autosave failed: card full?" :
                                                    contains(text, "write") ? "autosave failed: can't write" : "autosave failed");
            }
            autosave_.active = false;
            autosave_.done = true;
            append(set_.key, key_bytes, 0, autosave_.load_key);
            read_set();
            set_.clearing = false;
            set_to(kSetClear);
            return;
        }
        write_result(set_.bit, text);
        set_to(kSetDone);
    }
    static bool contains(const char* text, const char* part) {
        for (u32 k = 0; text[k]; ++k) {
            u32 j = 0;
            while (part[j] && text[k + j] == part[j]) ++j;
            if (!part[j]) return true;
        }
        return false;
    }
    // A set file as it is on the card (false: none, or not a set).
    bool read_set_file(const char* path, SetFile& s) {
        typename M::File* f = M::file_open(path, "rb");
        if (!f) return false;
        const u32 n = M::file_read(&s, 1, sizeof s, f);
        M::file_close(f);
        bool ok = n == sizeof s && s.magic == set_magic && s.version == set_version && s.count <= slots && sealed(s);
        for (u32 i = 0; ok && i < s.count; ++i) { s.e[i].name[name_bytes - 1] = 0; ok = name_ok(s.e[i].name); }
        return ok;
    }
    static bool same_name(const char* a, const char* b) {
        u32 i = 0;
        for (; i < name_bytes && a[i] && a[i] == b[i]; ++i) {}
        return i == name_bytes || a[i] == b[i];
    }
    // 004f: keep only the latest save of each loop. A WAV the old set named for a slot
    // goes when the new set names another WAV for that same slot, nothing names it any
    // more, and no Save As copy shares it (.keep). A slot left out (cleared, or one
    // that did not load) keeps its file; files no set ever named are never touched.
    void cleanup(const SetFile& old, const SetFile& now) {
        const char* gone[slots];
        u32 count = 0;
        for (u32 i = 0; i < old.count; ++i) {
            const SetEntry& e = old.e[i];
            bool replaced = false, named = false;
            for (u32 j = 0; j < now.count; ++j) {
                if (now.e[j].slot == e.slot && !same_name(now.e[j].name, e.name)) replaced = true;
                if (same_name(now.e[j].name, e.name)) named = true;
            }
            if (replaced && !named && e.slot < slots && !unloaded_[e.slot].used) gone[count++] = e.name;
        }
        if (!count) return;
        if (!read_keep<M>([&](const char* record, u32, u32) {
            for (u32 k = 0; k < count; ++k)
                if (same_name(record, gone[k])) { gone[k] = gone[--count]; break; }
            return true;
        })) return;
        for (u32 k = 0; k < count; ++k) {
            char path[96];
            append(path, sizeof path, append(path, sizeof path, 0, save_folder), gone[k]);
            if (M::file_exists(path)) { M::remove_file(path); ++autosave_.removed; }
        }
    }
    // 004f: a progress note for the GUI (stage 1), then on. Before an autosave, a file
    // a loop came from that was deleted (on a Mac) is written again, as for a save.
    void set_notice() {
        if (autosave_.after == kSetSave) {
            for (u32 i = 0; i < slots; ++i) {
                if (!slot_file_[i][0]) continue;
                char path[96];
                append(path, sizeof path, append(path, sizeof path, 0, save_folder), slot_file_[i]);
                if (!M::file_exists(path)) slot_file_[i][0] = 0;
            }
        }
        write_loaded(1, "", autosave_.notice);
        autosave_.held = 0;
        set_to(kSetHold);
    }
    void write_loaded(u32 stage, const char* note, const char* text) {
        Loaded a;
        for (u32 k = 0; k < sizeof a; ++k) reinterpret_cast<unsigned char*>(&a)[k] = 0;
        a.magic = loaded_magic;
        a.seq = set_.seq;
        a.stage = !stage && set_.no_manifest ? 2u : stage;
        append(a.note, sizeof a.note, 0, note);
        append(a.text, sizeof a.text, 0, text);
        if (stage == 0) {   // 004h: the loops' rows, for the GUI (every recorded loop, loaded or kept)
            for (u32 i = 0; i < slots; ++i) {
                if (slot_[i].state() != Slot::kLoop) continue;
                a.bank[i][0] = static_cast<unsigned char>(bars_index(slot_[i].bars_setting) + 1);
                a.bank[i][1] = static_cast<unsigned char>((slot_[i].level_index & 15u) + 1);
            }
        }
        typename M::File* f = M::file_open(loaded_temporary, "wb");
        bool ok = f && M::file_write(&a, 1, sizeof a, f) == sizeof a;
        if (f && !M::file_close(f)) ok = false;
        if (ok) { M::remove_file(loaded_file); ok = M::rename_file(loaded_temporary, loaded_file); }
        if (!ok) M::remove_file(loaded_temporary);
    }
    void load_fail(u32& counter) {
        if (set_.file_handle) { M::file_close(set_.file_handle); set_.file_handle = nullptr; }
        if (set_.p) { M::release(set_.p); held_bytes_ = held_bytes_ - set_.bytes; set_.p = nullptr; }
        ++counter;
        ++set_.entry;
        set_.step = 0;
    }
    // One step a job: open and check a WAV and take its memory, then 32 KB at a time.
    void set_load() {
        if (set_.entry >= set_.file.count) { compose_loaded(); set_to(kSetAnswer); return; }
        const SetEntry& e = set_.file.e[set_.entry];
        if (set_.step == 0) {
            char path[96];
            append(path, sizeof path, append(path, sizeof path, 0, save_folder), e.name);
            set_.file_handle = M::file_open(path, "rb");
            if (!set_.file_handle) { load_fail(set_.missing); return; }
            unsigned char h[wav_header_bytes], want[wav_header_bytes];
            wav_header(want, e.frames);
            bool same = M::file_read(h, 1, wav_header_bytes, set_.file_handle) == wav_header_bytes;
            for (u32 k = 0; same && k < wav_header_bytes; ++k) same = h[k] == want[k];
            if (!same) { load_fail(set_.bad); return; }
            const u32 frames = e.frames;
            const u32 tent = frames < tentative_frames ? frames : tentative_frames;
            const u32 full = (2 * frames + tent) * 4;
            u32* p = nullptr;
            bool undo = false;
            u32 bytes = 0;
            // Give every remaining recording priority over this slot's undo buffer.
            u32 reserve = 0;
            for (u32 i = set_.entry + 1; i < set_.file.count; ++i)
                reserve += set_.file.e[i].frames * 4u;
            if (full + reserve <= budget()) { p = static_cast<u32*>(M::allocate(full)); if (p) { undo = true; bytes = full; } }
            const u32 scratch = (frames + tent) * 4;
            if (!p && scratch + reserve <= budget()) {
                p = static_cast<u32*>(M::allocate(scratch));
                if (p) bytes = scratch;
            }
            if (!p && frames * 4 <= budget()) { p = static_cast<u32*>(M::allocate(frames * 4)); if (p) bytes = frames * 4; }
            if (!p) {
                unloaded_[e.slot] = e;
                load_fail(set_.no_memory);
                return;
            }
            held_bytes_ = held_bytes_ + bytes;
            set_.p = p; set_.bytes = bytes; set_.undo = undo; set_.frames = frames; set_.read = 0;
            set_.step = 1;
            return;
        }
        const u32 left = set_.frames - set_.read;
        const u32 n = left < load_chunk_frames ? left : load_chunk_frames;
        if (M::file_read(set_.p + set_.read, 4, n, set_.file_handle) != n) { load_fail(set_.bad); return; }
        set_.read += n;
        if (set_.read < set_.frames) return;
        M::file_close(set_.file_handle);
        set_.file_handle = nullptr;
        set_to(kSetInstall);
    }
    // The popup after a load (at most 31 characters; empty: nothing to say).
    void compose_loaded() {
        char* t = set_.text;
        const u32 size = sizeof set_.text;
        t[0] = 0;
        const u32 problems = set_.missing + set_.bad + set_.no_memory + set_.skipped;
        if (set_.unreadable) { append(t, size, 0, "saved loops unreadable"); return; }
        if (!set_.loaded && !problems) {
            if (set_.dropped) append(t, size, 0, "unsaved loops dropped");
            else if (set_.had) append(t, size, 0, "loops cleared");
            return;
        }
        u32 k = 0;
        if (!problems) {
            k = append(t, size, 0, "loops loaded (");
            k = append_number(t, size, k, set_.loaded);
            append(t, size, k, set_.dropped ? "), unsaved gone" : ")");
            return;
        }
        k = append(t, size, 0, "loaded ");
        k = append_number(t, size, k, set_.loaded);
        k = append(t, size, k, ", ");
        if (set_.missing) { k = append_number(t, size, k, set_.missing); append(t, size, k, " missing"); }
        else if (set_.bad) { k = append_number(t, size, k, set_.bad); append(t, size, k, " unreadable"); }
        else if (set_.no_memory) {
            k = append(t, size, k, "no memory");
            for (u32 i = 0; i < slots; ++i) if (unloaded_[i].used) {
                k = append(t, size, k, " ");
                k = append_number(t, size, k, i + 1);
            }
        }
        else { k = append_number(t, size, k, set_.skipped); append(t, size, k, " kept yours"); }
    }
    void set_answer() {
        write_loaded(0, autosave_.note, set_.text);
        set_to(kSetDone);
    }
};
template <class M> Engine<M>* Engine<M>::registry_[32];
template <class M> u32 Engine<M>::registered_;
}
