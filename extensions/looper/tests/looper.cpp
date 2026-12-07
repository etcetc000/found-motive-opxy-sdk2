// Host tests for Looper 003e. Synthetic stereo input, simulated transport, button,
// background worker, sample pool, card (files) and the GUI's save flow.
#include "../extension.cpp"
// 001c: the SDK's own side frame coding, so these tests send frames as the device does.
#include <../platform/opxy-1.2.1/live_input_transport.hpp>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <new>
#include <set>
#include <random>
#include <string>
#include <vector>

namespace fake {
struct Job { void (*f)(opxy::u32); opxy::u32 arg; long long at; };
std::vector<Job> queue;
long long block_no = 0;
long long delay = 0;          // blocks before a posted job runs
bool fail = false;            // allocation fails
opxy::u32 base_in_use = 4u << 20;
std::map<void*, opxy::u32> blocks;
opxy::u32 sum = 0, posts = 0, base_sum = 0;
// This test's pool use: blocks earlier tests' engines still hold are not counted.
opxy::u32 mine() { return sum - base_sum; }
bool ext_held = false;
int bank = 0;
opxy::u32 rows[7] = {0, 2, 15, 15, 2, 0, 1};
std::string popup;
std::vector<std::string> popups;   // 004e: every popup, in order
std::vector<std::string> card_log;   // 004f: renames and removals, in order
std::vector<std::string> debug_popups;
// The card: files and folders, a capacity, and every call made outside a job counted.
std::map<std::string, std::vector<unsigned char>> files;
std::map<std::string, bool> folders = {{"/fat32", true}, {"/fat32/samples", true}};
size_t card_bytes = 1u << 30;   // free space on the card
bool in_job = false;
opxy::u32 outside_calls = 0, pool_outside = 0, file_calls = 0;
opxy::u32 command_bit = 0;
opxy::u32 ms = 0;
opxy::u32 published = 0, gui_bpm = 1200;
bool gui_playing = false;
opxy::u32 gui_ticks = 0;
opxy::u32 generation = 7;   // 004e: stock's project generation word
opxy::u32 engine_keys;   // 004g: live_input::engine_page_keys()
opxy::u32 banked[4][8];   // 004h: live_input::set_banked's values
bool loading = false;
bool side_on = false;
opxy::u32 side_value = 0, side_since = 0, side_ticks = 0, sides = 0;
// The SDK's publish at the start of each GUI tick: a side frame ends after two ticks and 8 ms.
void gui_publish() {
    if (side_on && side_ticks >= 2 && ms - side_since >= 8) side_on = false;
    else if (side_on) ++side_ticks;
}
struct File { std::string path; size_t pos; bool write; };
std::string parent(const std::string& p) { const size_t k = p.rfind('/'); return k == std::string::npos ? "" : p.substr(0, k); }
size_t used() { size_t n = 0; for (auto& f : files) n += f.second.size(); return n; }
void run(bool all = false) {
    std::vector<Job> keep;
    std::vector<Job> now;
    for (const Job& j : queue) (all || block_no - j.at >= delay ? now : keep).push_back(j);
    queue = keep;
    in_job = true;
    for (const Job& j : now) j.f(j.arg);
    in_job = false;
}
void reset_pool() { run(true); }
}

namespace opxy { namespace live_input {
void post(void (*job)(u32), u32 arg) { fake::queue.push_back({job, arg, fake::block_no}); ++fake::posts; }
void* pool_allocate(u32 bytes) {
    if (!fake::in_job) ++fake::pool_outside;
    if (fake::fail) return nullptr;
    void* p = std::malloc(bytes);
    std::memset(p, 0x5a, bytes);   // stale data: the engine must never read what it did not write
    fake::blocks[p] = bytes;
    fake::sum += bytes;
    return p;
}
void pool_free(void* block) {
    if (!fake::in_job) ++fake::pool_outside;
    auto it = fake::blocks.find(block);
    if (it == fake::blocks.end()) { std::fprintf(stderr, "free of unknown block\n"); std::abort(); }
    fake::sum -= it->second;
    fake::blocks.erase(it);
    std::free(block);
}
u32 pool_in_use() { return fake::base_in_use + fake::mine(); }
void barrier() {}
void button(bool held) { fake::ext_held = held; }
u32 step_bank(i32 delta) {
    int b = fake::bank + delta;
    fake::bank = b < 0 ? 0 : b > 3 ? 3 : b;
    fake::rows[0] = fake::bank;
    return fake::bank;
}
u32 choice(u32 row) { return fake::rows[row]; }
// 004h: the engine page's turns edit the rows (clamped to their choices); a set's
// loops give the banked rows their values (fake::banked records them).
u32 step_row(u32 row, i32 delta) {
    const int top = row == 1 ? 5 : row == 2 ? 15 : 7;
    const int v = static_cast<int>(fake::rows[row]) + delta;
    fake::rows[row] = v < 0 ? 0 : v > top ? top : v;
    return fake::rows[row];
}
void set_banked(u32 bank, u32 row, u32 value) {
    fake::banked[bank & 3][row & 7] = value;
    if (static_cast<int>(bank) == fake::bank) fake::rows[row] = value;
}
u32 command() { fake::command_bit ^= 1u; return fake::command_bit; }
void popup(const char* text) {
    const std::string t = text;
    if (t.compare(0, 3, "a: ") == 0 || t.compare(0, 3, "g: ") == 0) fake::debug_popups.push_back(t);   // 003c debug lines
    else { fake::popup = t; fake::popups.push_back(t); }
}
u32 now_ms() { return fake::ms; }
u32 published() { return fake::published; }
void gui_transport(u32& bpm_x10, bool& playing, u32& ticks96) { bpm_x10 = fake::gui_bpm; playing = fake::gui_playing; ticks96 = fake::gui_ticks; }
// Side frames as the SDK sends them: one at a time, for at least two GUI ticks and 8 ms.
// 001c: through the SDK's real coding (live_input_transport.hpp) with this looper's own
// rows, as live_input_menu.cpp packs the word and live_input_stock.cpp unpacks it, so a
// row table that leaves no marker (001b: every frame refused) fails here too.
bool side(u32 payload) {
    namespace lt = ::opxy::platform::live_input_transport;
    const auto& rows = ::opxy::extensions::looper::input_controls;
    const u32 bits = lt::side_capacity(rows);
    if (fake::side_on || !bits || (bits < 32 && payload >> bits)) return false;
    u32 decoded = 0;
    if (!lt::side_unpack(rows, lt::tag | lt::side_pack(rows, payload), decoded) || decoded != payload) return false;
    fake::side_on = true; fake::side_value = decoded; fake::side_since = fake::ms; fake::side_ticks = 1; ++fake::sides;
    return true;
}
u32 side_bits() { return ::opxy::platform::live_input_transport::side_capacity(::opxy::extensions::looper::input_controls); }
u32 project_generation() { return fake::generation; }
bool project_loading() { return fake::loading; }
u32 engine_page_keys() { return fake::engine_keys; }   // 004g
namespace {
void card_call() { ++fake::file_calls; if (!fake::in_job) ++fake::outside_calls; }
}
File* file_open(const char* path, const char* mode) {
    card_call();
    const std::string p = path;
    if (mode[0] == 'r') {
        if (!fake::files.count(p)) return nullptr;
        return new fake::File{p, 0, mode[1] == '+' || (mode[1] && mode[2] == '+')};
    }
    if (!fake::folders.count(fake::parent(p))) return nullptr;
    fake::files[p].clear();
    return new fake::File{p, 0, true};
}
u32 file_read(void* to, u32 size, u32 count, File* file) {
    card_call();
    fake::File* f = static_cast<fake::File*>(file);
    const std::vector<unsigned char>& d = fake::files[f->path];
    const size_t n = std::min<size_t>(count, (d.size() - f->pos) / size);
    std::memcpy(to, d.data() + f->pos, n * size);
    f->pos += n * size;
    return static_cast<u32>(n);
}
u32 file_write(const void* from, u32 size, u32 count, File* file) {
    card_call();
    fake::File* f = static_cast<fake::File*>(file);
    const size_t room = fake::card_bytes > fake::used() ? fake::card_bytes - fake::used() : 0;
    const size_t n = std::min<size_t>(count, room / size);
    std::vector<unsigned char>& d = fake::files[f->path];
    const unsigned char* b = static_cast<const unsigned char*>(from);
    for (size_t k = 0; k < n * size; ++k) {   // in place where it already has bytes (r+b), else appended
        if (f->pos < d.size()) d[f->pos] = b[k]; else d.push_back(b[k]);
        ++f->pos;
    }
    return static_cast<u32>(n);
}
void file_close(File* file) { card_call(); delete static_cast<fake::File*>(file); }
bool rename_file(const char* from, const char* to) {
    card_call();
    fake::card_log.push_back(std::string("rename ") + to);
    if (!fake::files.count(from) || fake::files.count(to) || !fake::folders.count(fake::parent(to))) return false;
    fake::files[to] = fake::files[from];
    fake::files.erase(from);
    return true;
}
void remove_file(const char* path) { card_call(); if (fake::files.count(path)) fake::card_log.push_back(std::string("remove ") + path); fake::files.erase(path); }
void make_folder(const char* path) { card_call(); if (fake::folders.count(fake::parent(path))) fake::folders[path] = true; }
bool file_exists(const char* path) { card_call(); return fake::files.count(path) != 0; }
}}

namespace {
using namespace opxy;
using ::looper::Settings;
using ::looper::Button;
using ::looper::Slot;
typedef ::looper::Engine<opxy::extensions::looper::Pool> E;
const u32 B = 64;
const u32 R = 44100;
int failures = 0, checks = 0;
#define EXPECT(c, name) do { ++checks; if (!(c)) { std::fprintf(stderr, "Failed: %s (line %d)\n", name, __LINE__); ++failures; } } while (0)

// Distinct, deterministic 16-bit inputs per channel and absolute frame.
i32 vl(long long f) { return static_cast<i32>((f * 7919) % 40000) - 20000; }
i32 vr(long long f) { return static_cast<i32>((f * 104729 + 12345) % 40000) - 20000; }
u32 in_pair(long long f) { return ::looper::pack(vl(f), vr(f)); }

struct Sim {
    E& e;
    Settings s;
    u32 bpm = 1200;
    bool playing = false, held = false, input_on = true;
    long long frame = 0, play_frames = 0;
    u32 pending = 0;
    bool save = false;
    u32 save_bit = 0;
    // A save's expected file: the loop as it sounded when the copy began.
    std::vector<u32> expect_copy;
    bool capture = false;
    u32 cap_edits = 0;
    i32 out[2 * 64], in[2 * 64];
    // Where each slot's take started (absolute frame), -1 until it does.
    long long take_start[4] = {-1, -1, -1, -1};
    Slot::State last_state[4] = {Slot::kEmpty, Slot::kEmpty, Slot::kEmpty, Slot::kEmpty};
    u32 last_bar = ~0u;
    long long downbeats = 0, bad_phase = 0, worst_phase = 0;
    bool check_phase = false;
    u32 cmd = 0;          // 004h: a loop command (op << 2 | loop) for the next block
    bool smooth = false;  // 004h: a 220 Hz sine in, for the click checks
    explicit Sim(E& engine) : e(engine), s(::looper::defaults()) {
        s.dry = 0; s.limit = false; s.decay = ::looper::unity;
        fake::reset_pool();
        fake::delay = 0; fake::fail = false; fake::base_in_use = 4u << 20;
        fake::base_sum = fake::sum;
    }
    u32 ticks() const { return static_cast<u32>(play_frames * bpm * 96 / (600LL * 44100)); }
    void step() {
        const Transport t = {bpm, ticks(), playing};
        const Button b = {pending, held, save, save_bit, cmd};
        pending = 0;
        cmd = 0;
        save = false;
        e.prepare(s, t, b);
        if (capture && e.save_phase() == E::save_copy_phase &&
            (e.save_copied() == 0 || e.slot(s.slot).edits() != cap_edits)) {
            const Slot& sl = e.slot(s.slot);
            cap_edits = sl.edits();   // the copy restarts in this block: it must match from here
            expect_copy.resize(sl.length());
            for (u32 k = 0; k < sl.length(); ++k) expect_copy[k] = sl.sample(k);
        }
        if (check_phase && e.bar_count() != last_bar && playing) {
            ++downbeats;
            for (u32 i = 0; i < 4; ++i) {
                const Slot& sl = e.slot(i);
                if (sl.state() != Slot::kLoop || sl.mode() == Slot::kStop || !sl.play_gain()) continue;
                const u32 L = sl.length(), N = sl.loop_bars();
                const u32 expected = (e.bar_count() % N) * L / N;
                const u32 p = sl.position();
                const u32 d = p >= expected ? p - expected : expected - p;
                const u32 dist = d < L - d ? d : L - d;
                if (dist > static_cast<u32>(worst_phase)) worst_phase = dist;
                if (dist > 2 * B) ++bad_phase;
            }
        }
        last_bar = playing ? e.bar_count() : ~0u;
        for (u32 i = 0; i < B; ++i) {
            const long long f = frame + i;
            const i32 sm = smooth ? static_cast<i32>(std::sin(f * (2 * 3.14159265358979 * 220 / R)) * 12000) * 128 : 0;
            in[2 * i] = out[2 * i] = input_on ? (smooth ? sm : vl(f) * 128) : 0;
            in[2 * i + 1] = out[2 * i + 1] = input_on ? (smooth ? sm : vr(f) * 128) : 0;
        }
        e.process(out);
        for (u32 i = 0; i < 4; ++i) {
            const Slot::State st = e.slot(i).state();
            if (st == Slot::kRecording && last_state[i] != Slot::kRecording)
                take_start[i] = frame;   // refined below: the engine may reach back (grace)
            last_state[i] = st;
        }
        frame += B;
        if (playing) play_frames += B;
        ++fake::block_no;
        fake::run();
    }
    void run(double seconds) { const long long n = static_cast<long long>(seconds * R / B + 0.5); for (long long i = 0; i < n; ++i) step(); }
    void blocks(u32 n) { for (u32 i = 0; i < n; ++i) step(); }
    void until(bool (*done)(const Sim&), double max_seconds) {
        const long long n = static_cast<long long>(max_seconds * R / B);
        for (long long i = 0; i < n && !done(*this); ++i) step();
    }
    // A press held for `ms` milliseconds, then released.
    void press(double ms = 120) {
        pending = 1; held = true;
        const u32 n = static_cast<u32>(ms * R / 1000 / B) + 1;
        for (u32 i = 0; i < n; ++i) step();
        held = false;
        step();
    }
    void double_press() { press(60); run(0.1); press(60); }
    void hold() { press(2100); }
    void select(u32 slot, u32 bars) { s.slot = slot; s.bars = bars; step(); }
};

void card_reset(bool with_folder = true);
long long wav_frames(const std::string& path);

// The absolute frame where slot i's loop frame 0 was recorded: the first frame its
// content matches, searched back from the block it began in.
long long locate_start(const Sim& sim, u32 i) {
    const Slot& sl = sim.e.slot(i);
    for (long long back = 0; back < 8000; ++back) {
        const long long s = sim.take_start[i] - back;
        bool ok = true;
        for (u32 k = 400; k < 420 && ok; ++k) ok = sl.sample(k) == in_pair(s + k);
        if (ok) return s;
    }
    return -1;
}
bool content_matches(const Sim& sim, u32 i, long long start, u32 from, u32 to) {
    const Slot& sl = sim.e.slot(i);
    for (u32 k = from; k < to; ++k) if (sl.sample(k) != in_pair(start + k)) return false;
    return true;
}
long long true_downbeat(u32 bar, u32 bpm) { return static_cast<long long>(bar) * 105840000LL * 1 / bpm; }

void test_passthrough() {
    static E e;
    Sim sim(e);
    sim.s = ::looper::defaults();   // dry 100%, limiter on
    std::mt19937 rng(7);
    bool exact = true;
    auto block = [&](bool playing, u32 presses) {
        const Transport t = {1200, 0, playing};
        const Button b = {presses, false, false, 0};
        e.prepare(sim.s, t, b);
        i32 buf[128], copy[128];
        for (u32 i = 0; i < 128; ++i) copy[i] = buf[i] = static_cast<i32>(rng());
        e.process(buf);
        fake::run(true);
        exact = exact && std::memcmp(buf, copy, sizeof buf) == 0;
    };
    for (u32 k = 0; k < 300; ++k) block(false, 0);
    EXPECT(exact, "empty looper is bit-exact pass-through at full scale");
    block(false, 1);   // arm while the sequencer is stopped
    EXPECT(e.slot(0).state() == Slot::kArmed, "a press while stopped arms");
    for (u32 k = 0; k < 300; ++k) block(false, 0);
    EXPECT(exact, "an armed slot is still bit-exact pass-through");
    EXPECT(fake::mine() > 0, "arming took memory from the pool");
}

void test_take_on_grid() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 2);
    sim.run(0.3);
    sim.press();   // 0.3 s into bar 1: past the grace, waits for the next 2-bar line
    EXPECT(e.slot(0).state() == Slot::kArmed, "armed mid-bar");
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kRecording; }, 10);
    const long long db = true_downbeat(2, 1200);
    EXPECT(sim.take_start[0] >= db && sim.take_start[0] <= db + 2 * B, "recording starts on the bar 3 line (2-bar grid)");
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    const Slot& sl = e.slot(0);
    EXPECT(sl.length() == ::looper::bar_frames(2, 1200), "the take is exactly 2 bars (88200 frames)");
    EXPECT(sl.loop_bars() == 2, "loop bars");
    const long long S = sim.take_start[0];
    EXPECT(content_matches(sim, 0, S, ::looper::fade, sl.length()), "stereo content is the input from the downbeat, both channels");
    // Playback: the loop repeats in time; dry is 0 and the limiter off, so the output is the loop.
    sim.run(0.5);
    bool exact = true;
    for (u32 b = 0; b < 2000; ++b) {
        sim.step();
        for (u32 f = 0; f < B; ++f) {
            const long long F = sim.frame - B + f;
            const u32 p = static_cast<u32>((F - S) % sl.length());
            if (p < ::looper::fade + 2) continue;
            const u32 h = sl.sample(p);
            exact = exact && sim.out[2 * f] == (::looper::lo(h) * 128) && sim.out[2 * f + 1] == (::looper::hi(h) * 128);
        }
    }
    EXPECT(exact, "the loop plays back sample-exact, locked to where it was recorded");
    EXPECT(sl.resyncs() == 0, "no resync needed at a steady tempo");
}

void test_lengths_locked() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.check_phase = true;
    const u32 bars[4] = {1, 2, 4, 8};
    const double arm_at[4] = {0.37, 1.9, 2.6, 5.2};   // seconds
    double t = 0;
    for (u32 i = 0; i < 4; ++i) {
        sim.run(arm_at[i] - t); t = arm_at[i];
        sim.select(i, bars[i]);
        sim.press();
        t += 0.12;
    }
    sim.run(60);
    u32 loops = 0;
    for (u32 i = 0; i < 4; ++i) {
        const Slot& sl = e.slot(i);
        if (sl.state() != Slot::kLoop) continue;
        ++loops;
        EXPECT(sl.length() == ::looper::bar_frames(bars[i], 1200), "each slot has its own length");
        const long long S = locate_start(sim, i);
        // Each take starts on a bar line that is a multiple of its length.
        const long long bar = (S * 1200 + 52920000) / 105840000;
        EXPECT(S >= 0 && bar % bars[i] == 0, "a take starts on a downbeat of its own length");
    }
    EXPECT(loops == 4, "four slots recorded");
    sim.run(240);   // 4 more minutes, 120 bars
    EXPECT(sim.bad_phase == 0, "every slot stays on the bar grid at every downbeat (within 2 blocks)");
    u32 resyncs = 0;
    for (u32 i = 0; i < 4; ++i) resyncs += e.slot(i).resyncs();
    std::printf("phase: %lld downbeats, worst %lld frames off the grid, %u resyncs over 5 min\n",
                sim.downbeats, sim.worst_phase, resyncs);
    // At a 16-bar line every loop is at its top.
    sim.check_phase = false;
    sim.until([](const Sim& s) { return s.e.bar_count() % 16 == 0; }, 40);
    for (u32 i = 0; i < 4; ++i) {
        const u32 p = e.slot(i).position(), L = e.slot(i).length();
        EXPECT(p < 4 * B || L - p < 4 * B, "all loops meet at their tops on a 16-bar line");
    }
}

void test_sixteen_bars() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 16);
    sim.run(0.5);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 80);
    const Slot& sl = e.slot(0);
    EXPECT(sl.length() == 1411200, "16 bars at 120 BPM: 1,411,200 frames (32 s)");
    EXPECT(sl.mem_undo, "with undo memory");
    const long long S = locate_start(sim, 0);
    EXPECT(S == true_downbeat(16, 1200) - (true_downbeat(16, 1200) % B) + (true_downbeat(16, 1200) % B ? B : 0) || S >= true_downbeat(16, 1200), "starts on bar 17");
    EXPECT(content_matches(sim, 0, S, ::looper::fade, sl.length()), "32 s of stereo recorded exactly");
    std::printf("16 bars at 120 BPM: %u frames, %u bytes held (loop, undo copy and tentative layer)\n", sl.length(), sl.mem_bytes);
}

void test_grace() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 2);
    // To just after the bar 3 line (bar_count 2), then press 50 ms late.
    sim.until([](const Sim& s) { return s.e.bar_count() == 2; }, 10);
    const long long line = sim.frame - B;
    sim.run(0.05);
    sim.press();
    EXPECT(e.slot(0).state() == Slot::kRecording, "a press 50 ms late records at once");
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    const long long S = locate_start(sim, 0);
    EXPECT(S == line, "the take reaches back to the downbeat it just missed");
    EXPECT(content_matches(sim, 0, S, ::looper::fade, e.slot(0).length()), "including what was played before the press");
    // 150 ms late is too late: it waits for the next 2-bar line.
    static E e2;
    Sim late(e2);
    late.playing = true;
    late.select(0, 2);
    late.until([](const Sim& s) { return s.e.bar_count() == 2; }, 10);
    late.run(0.15);
    late.press();
    EXPECT(e2.slot(0).state() == Slot::kArmed, "a press 150 ms late waits for the next line");
}

void test_memory_latency() {
    for (int pass = 0; pass < 2; ++pass) {
        static E e[2];
        Sim sim(e[pass]);
        fake::delay = pass ? 700 : 200;   // 0.29 s or 1.0 s before the worker runs the job
        sim.playing = true;
        sim.select(0, 2);
        // Arm 20 ms before the bar 3 line (bar_count 2).
        sim.until([](const Sim& s) { return s.play_frames + 20 * 44 >= true_downbeat(2, 1200); }, 10);
        sim.press(30);
        sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 20);
        const long long S = locate_start(sim, 0);
        const long long want = pass ? true_downbeat(4, 1200) : true_downbeat(2, 1200);
        EXPECT(S >= want && S <= want + 2 * B, pass ? "memory 1 s late: the take moves to the next 2-bar line"
                                                    : "memory 0.29 s late: the take still starts on its downbeat");
        EXPECT(content_matches(sim, 0, S, ::looper::fade, e[pass].slot(0).length()), "and its content is exact (from the ring)");
    }
    fake::delay = 0;
}

void test_overdub_undo() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 1);
    sim.run(0.2);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    sim.run(0.3);
    const Slot& sl = e.slot(0);
    const u32 L = sl.length();
    std::vector<u32> before(L), after(L);
    for (u32 i = 0; i < L; ++i) before[i] = sl.sample(i);
    const long long S = locate_start(sim, 0);
    EXPECT(S >= 0, "take located");
    // Overdub for 1.2 s (more than a 1-bar loop's 2 s? no: 1.2 s of a 2 s loop).
    sim.press();
    EXPECT(sl.mode() == Slot::kDub, "press while playing: overdub");
    const long long dub_from = sim.frame;
    sim.run(1.0);
    sim.press();
    const long long dub_to = sim.frame;
    EXPECT(sl.mode() == Slot::kPlay, "press again: back to play");
    sim.run(3);   // the tentative layer commits
    EXPECT(!sl.tentative() && !sl.busy(), "layer committed");
    for (u32 i = 0; i < L; ++i) after[i] = sl.sample(i);
    // Mid-layer frames: old + input (decay 100%, through the 16-bit soft knee).
    u32 good = 0, total = 0;
    for (long long F = dub_from + 4000; F < dub_to - 8000; F += 97) {
        const u32 p = static_cast<u32>((F - S) % L);
        const u32 o = before[p];
        const u32 want = ::looper::pack(::looper::limit::soft_i16(::looper::lo(o) + vl(F)),
                                        ::looper::limit::soft_i16(::looper::hi(o) + vr(F)));
        ++total;
        if (after[p] != want && total - good < 3)
            std::printf("dub mismatch F=%lld p=%u old=%d in=%d got=%d want=%d (dub %lld..%lld)\n", F, p, ::looper::lo(o), vl(F),
                        ::looper::lo(after[p]), ::looper::lo(want), dub_from, dub_to);
        if (after[p] != want && total - good < 3)
            for (int d = -3000; d <= 3000; ++d)
                if (::looper::lo(after[p]) == ::looper::limit::soft_i16(::looper::lo(o) + vl(F + d)) &&
                    ::looper::lo(after[p + 1]) == ::looper::limit::soft_i16(::looper::lo(before[p + 1]) + vl(F + 1 + d)))
                    std::printf("  matches input offset %d\n", d);
        good += after[p] == want;
    }
    EXPECT(total > 100 && good == total, "overdub adds the input to the loop, in time, per channel");
    sim.hold();
    sim.run(0.5);
    bool undone = true;
    for (u32 i = 0; i < L; ++i) undone = undone && sl.sample(i) == before[i];
    EXPECT(undone && sl.redo_available(), "hold 2 s: undo restores the loop exactly");
    sim.hold();
    sim.run(0.5);
    bool redone = true;
    for (u32 i = 0; i < L; ++i) redone = redone && sl.sample(i) == after[i];
    EXPECT(redone && sl.undo_available(), "hold again: redo");
    EXPECT(sl.mode() == Slot::kPlay, "still playing after undo and redo");
    // Double press: stop, and the overdub its first press started is thrown away.
    sim.double_press();
    EXPECT(sl.mode() == Slot::kStop, "double press: stop");
    sim.run(3);
    bool same = true;
    for (u32 i = 0; i < L; ++i) same = same && sl.sample(i) == after[i];
    EXPECT(same, "the double press's stray overdub is discarded");
    // Press while stopped: plays again, in time.
    sim.press();
    EXPECT(sl.mode() == Slot::kPlay, "press while stopped: play");
    sim.run(0.5);
    const u32 p = sl.position();
    const u32 want = static_cast<u32>((sim.frame - S) % L);
    const u32 d = p > want ? p - want : want - p;
    EXPECT(d < 3 * B || L - d < 3 * B, "it comes back in time with the bars");
    // Stop, then hold: clear, memory back to the pool.
    sim.double_press();
    sim.run(0.5);
    sim.hold();
    sim.run(0.5);
    EXPECT(sl.state() == Slot::kEmpty, "hold 2 s while stopped: clear");
    EXPECT(fake::mine() == 0 && e.held_bytes() == 0, "a cleared slot gives its memory back");
}

void test_transport() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 1);
    sim.press();   // grace at the start: records from bar 1
    EXPECT(e.slot(0).state() == Slot::kRecording, "a press at the sequencer start records from bar 1");
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    sim.select(1, 1);
    sim.run(0.3);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(1).state() == Slot::kLoop; }, 10);
    sim.run(0.3);
    sim.double_press();   // slot 2 muted
    sim.run(1);
    // Stop the sequencer: loops fade out, then the output is the input again.
    sim.s.dry = ::looper::unity;
    sim.s.limit = true;
    sim.playing = false;
    sim.blocks(20);
    EXPECT(!e.slot(0).audible() && e.slot(0).will_play(), "stop: the loop goes quiet and will play on start");
    bool exact = true;
    for (u32 b = 0; b < 200; ++b) { sim.step(); exact = exact && std::memcmp(sim.in, sim.out, sizeof sim.in) == 0; }
    EXPECT(exact, "sequencer stopped: bit-exact pass-through");
    // Arm slot 3 while stopped.
    sim.select(2, 1);
    sim.press();
    EXPECT(e.slot(2).state() == Slot::kArmed, "a press while stopped arms");
    // While stopped, a press on a recorded slot chooses whether it plays on start.
    sim.select(1, 1);
    sim.press();
    EXPECT(e.slot(1).will_play(), "press while stopped: slot 2 will play");
    sim.press();
    EXPECT(!e.slot(1).will_play(), "press again: it stays muted");
    sim.run(0.5);
    sim.s.dry = 0; sim.s.limit = false;
    sim.play_frames = 0;
    sim.playing = true;
    const long long start = sim.frame;
    sim.step();
    EXPECT(e.slot(0).mode() == Slot::kPlay && e.slot(0).position() < 2 * B, "start: the loop restarts from its top");
    EXPECT(e.slot(1).mode() == Slot::kStop, "a muted slot stays muted");
    EXPECT(e.slot(2).state() == Slot::kRecording && sim.take_start[2] == start, "the armed slot records from the first beat");
    // Stopping during a take throws the take away.
    sim.run(0.5);
    sim.playing = false;
    sim.step();
    EXPECT(e.slot(2).state() == Slot::kEmpty, "stop during a take: the take is dropped");
    sim.run(0.2);
    EXPECT(fake::mine() == e.slot(0).mem_bytes + e.slot(1).mem_bytes, "its memory went back");
}

void test_tempo_change() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 2);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    sim.run(4);
    // The project tempo moves to 126 BPM: the loop keeps its length and restarts at its own
    // 2-bar lines instead of drifting.
    sim.bpm = 1260;
    const u32 L = e.slot(0).length();
    u32 restarts = 0, lines = 0;
    u32 last_bar = e.bar_count();
    for (u32 b = 0; b < 40000; ++b) {
        sim.step();
        if (e.bar_count() != last_bar) {
            last_bar = e.bar_count();
            if (last_bar % 2 == 0) {
                ++lines;
                const u32 p = e.slot(0).position();
                restarts += p < 2 * B || L - p < 2 * B ? 1 : 0;
            }
        }
    }
    EXPECT(e.slot(0).length() == L, "a tempo change keeps the loop's length");
    std::printf("tempo: %u lines, %u restarts\n", lines, restarts);
    EXPECT(lines > 10 && restarts == lines, "at another tempo the loop restarts at each of its own lines");
    sim.select(1, 2);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(1).state() == Slot::kLoop; }, 10);
    EXPECT(e.slot(1).length() == ::looper::bar_frames(2, 1260), "a new take uses the new tempo");
}

void test_memory_limits() {
    {
        static E e;
        Sim sim(e);
        fake::base_in_use = opxy::live_input::pool_capacity - (8u << 20) - (3u << 20);
        sim.playing = true;
        sim.select(0, 16);
        sim.press();
        sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 40);
        EXPECT(e.slot(0).loop_bars() == 8 && !e.slot(0).mem_undo, "3 MB free: 16 bars halves to 8, without undo");
    }
    {
        static E e;
        Sim sim(e);
        fake::base_in_use = opxy::live_input::pool_capacity - (8u << 20);
        sim.s = ::looper::defaults();
        sim.playing = true;
        sim.press();
        sim.blocks(5);
        EXPECT(e.slot(0).state() == Slot::kEmpty, "no room: the slot stays empty");
        bool exact = true;
        for (u32 b = 0; b < 100; ++b) { sim.step(); exact = exact && std::memcmp(sim.in, sim.out, sizeof sim.in) == 0; }
        EXPECT(exact, "and the input passes through untouched");
    }
    {
        static E e;
        Sim sim(e);
        fake::fail = true;
        sim.playing = true;
        sim.press();
        sim.blocks(5);
        EXPECT(e.slot(0).state() == Slot::kEmpty && fake::mine() == 0, "a failed allocation leaves the slot empty");
        fake::fail = false;
    }
    {
        static E e;
        Sim sim(e);
        fake::base_in_use = 10u << 20;   // a project with 10 MB of samples
        sim.playing = true;
        for (u32 i = 0; i < 4; ++i) { sim.select(i, 16); sim.press(); }
        sim.until([](const Sim& s) {
            for (u32 i = 0; i < 4; ++i) if (s.e.slot(i).state() != Slot::kLoop) return false;
            return true;
        }, 80);
        u32 total = 0;
        std::printf("four 16-bar slots at 120 BPM with 10 MB of samples:");
        for (u32 i = 0; i < 4; ++i) {
            const Slot& sl = e.slot(i);
            EXPECT(sl.state() == Slot::kLoop && sl.loop_bars() == 16, "all four slots hold 16 bars");
            total += sl.mem_bytes;
            std::printf(" slot %u %s%s", i + 1, sl.mem_undo ? "undo" : "no undo", i < 3 ? "," : "");
        }
        std::printf("; %u bytes held\n", total);
        EXPECT(total <= ::looper::arena_cap && total == e.held_bytes() && total == fake::mine(), "within the 32 MiB cap");
    }
    for (u32 pass = 0; pass < 2; ++pass) {
        static E e[2];
        Sim sim(e[pass]);
        fake::base_in_use = 10u << 20;
        sim.bpm = pass ? 600 : 1200;
        sim.playing = true;
        const u32 bars = pass ? 16 : 8;
        for (u32 i = 0; i < 4; ++i) { sim.select(i, bars); sim.press(); }
        sim.until([](const Sim& s) {
            for (u32 i = 0; i < 4; ++i) if (s.e.slot(i).state() != Slot::kLoop) return false;
            return true;
        }, 200);
        u32 total = 0, undo = 0, full = 0;
        for (u32 i = 0; i < 4; ++i) {
            total += e[pass].slot(i).mem_bytes;
            undo += e[pass].slot(i).mem_undo;
            full += e[pass].slot(i).loop_bars() == bars;
        }
        std::printf("four %u-bar slots at %u BPM: %u of 4 at full length, %u with undo, %u bytes held\n", bars, sim.bpm / 10, full, undo, total);
        EXPECT(pass || (full == 4 && undo == 4), "four 8-bar slots at 120 BPM all fit with undo");
    }
}

void test_slots_and_settings() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(1, 4);
    sim.s.level = 16384;
    sim.step();
    sim.select(2, 1);
    sim.s.level = ::looper::unity;
    sim.step();
    EXPECT(e.slot(1).bars_setting == 4 && e.slot(1).level_target == 16384, "a slot keeps its rows while another is selected");
    sim.press();
    EXPECT(e.slot(2).state() != Slot::kEmpty && e.slot(1).state() == Slot::kEmpty, "the button acts on the selected slot");
    // Two presses on different slots within 0.4 s are two single presses, not a double.
    sim.select(3, 1);
    sim.press(30);
    EXPECT(e.slot(3).state() != Slot::kEmpty && e.slot(2).state() != Slot::kEmpty, "switching slots never makes a double press");
}

void test_presses_during_take() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 1);
    sim.press();
    sim.run(0.5);
    sim.press();   // during the take: overdub follows it
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    EXPECT(e.slot(0).mode() == Slot::kDub, "a press during the take: overdub when it closes");
    sim.run(0.5);
    sim.press();
    EXPECT(e.slot(0).mode() == Slot::kPlay, "press: play");
    // Double press during a take throws it away; a press while armed cancels.
    sim.select(1, 1);
    sim.press();
    sim.run(0.3);
    EXPECT(e.slot(1).state() == Slot::kArmed, "armed");
    sim.press();
    EXPECT(e.slot(1).state() == Slot::kEmpty, "a press while armed cancels");
    sim.run(0.5);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(1).state() == Slot::kRecording; }, 10);
    sim.run(0.5);
    sim.double_press();
    EXPECT(e.slot(1).state() == Slot::kEmpty, "double press during a take discards it");
    sim.run(0.2);
    EXPECT(fake::mine() == e.slot(0).mem_bytes, "and gives its memory back");
    // While stopped: hold on a muted loop clears it.
    sim.playing = false;
    sim.select(0, 1);
    sim.run(0.2);
    sim.press();   // will play -> muted
    EXPECT(!e.slot(0).will_play(), "press while stopped mutes");
    sim.run(0.6);
    sim.hold();
    EXPECT(e.slot(0).state() == Slot::kEmpty, "hold while stopped on a muted loop clears it");
}

void test_reset_during_take() {
    static E e;
    Sim sim(e);
    sim.playing = true;
    sim.select(0, 1);
    sim.press();
    sim.run(0.5);
    EXPECT(e.slot(0).state() == Slot::kRecording, "recording");
    e.reset();   // monitoring blipped, or a skipped block
    EXPECT(e.slot(0).state() == Slot::kArmed, "a discontinuity sends the take back to armed");
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    const long long S = locate_start(sim, 0);
    EXPECT(S >= true_downbeat(1, 1200) && S <= true_downbeat(1, 1200) + 2 * B, "and it records again from the next bar");
    EXPECT(content_matches(sim, 0, S, ::looper::fade, e.slot(0).length()), "cleanly");
}

void test_limiter_and_seam() {
    static E e;
    Sim sim(e);
    sim.s.limit = true;
    sim.s.dry = ::looper::unity;
    sim.playing = true;
    // Full-scale square input on both channels.
    sim.input_on = true;
    for (u32 i = 0; i < 4; ++i) { sim.select(i, 1); sim.press(); }
    sim.until([](const Sim& s) { return s.e.slot(3).state() == Slot::kLoop; }, 10);
    for (u32 i = 0; i < 4; ++i) { sim.select(i, 1); sim.press(); }   // all four overdubbing
    i32 peak = 0;
    for (u32 b = 0; b < 3000; ++b) {
        sim.step();
        for (u32 k = 0; k < 128; ++k) { const i32 a = sim.out[k] < 0 ? -sim.out[k] : sim.out[k]; if (a > peak) peak = a; }
    }
    const double ceiling = 0.8911 * 4194304.0;
    EXPECT(peak <= ceiling, "limiter: never above -1 dB of the Aux input's full scale");
    std::printf("limiter: peak %.4f of Aux full scale with dry and four overdubbing loops\n", peak / 4194304.0);
    // Seam: a sine recorded into a 1-bar loop has no jump at the wrap.
    static E e2;
    Sim s2(e2);
    s2.playing = true;
    s2.select(0, 1);
    s2.press();
    s2.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 10);
    const Slot& sl = e2.slot(0);
    const u32 L = sl.length();
    i32 worst = 0;
    for (u32 i = 1; i < 16; ++i) {
        const i32 d = ::looper::lo(sl.sample((L - i) % L)) - ::looper::lo(sl.sample((L - i + 1) % L));
        if ((d < 0 ? -d : d) > worst) worst = d < 0 ? -d : d;
    }
    // The input is a sawtooth-like hash, so steps up to its own size are natural; the wrap
    // blends the following input into the head, so the wrap step is an input step.
    const i32 d = ::looper::lo(sl.sample(0)) - ::looper::lo(sl.sample(L - 1));
    const i32 natural = vl(1) - vl(0);
    EXPECT((d < 0 ? -d : d) <= (natural < 0 ? -natural : natural) + 1, "seam: the wrap step is no larger than the input's own step");
}

void test_extension_wiring() {
    namespace X = opxy::extensions;
    namespace keys = opxy::extensions::keys;
    using X::Context; using X::Control; using X::Actions;
    // Chord: Metronome + Record presses the button; the release lets it go.
    fake::ext_held = false;
    X::looper::queued_control(Context(), Control(keys::record, true, true, false, 0, keys::metronome), Actions());
    EXPECT(fake::ext_held, "Metronome + Record presses the looper button");
    X::looper::queued_control(Context(), Control(keys::record, false, true, false, 0, keys::none), Actions());
    EXPECT(!fake::ext_held, "its release lets go, even after Metronome");
    X::looper::queued_control(Context(), Control(keys::record, true, true, true, 0, keys::none), Actions());
    EXPECT(!fake::ext_held, "plain Record is left to stock");
    X::looper::queued_control(Context(), Control(keys::record, true, false, false, 0, keys::metronome), Actions());
    EXPECT(!fake::ext_held, "a chord stock did not accept as input does nothing");
    static std::string shown;
    struct Show { static void f(const char* t) { shown = t; } };
    const Actions actions(nullptr, &Show::f);
    fake::bank = 0; fake::rows[0] = 0; fake::rows[1] = 3;
    X::looper::queued_control(Context(), Control(keys::plus, true, true, false, 0, keys::metronome), actions);
    EXPECT(fake::bank == 1 && shown == "loop 2: 4 bars", "Metronome + plus: next slot, with a popup");
    fake::bank = 3; fake::rows[0] = 3; fake::rows[1] = 1;
    X::looper::queued_control(Context(), Control(keys::plus, true, true, false, 0, keys::metronome), actions);
    EXPECT(fake::bank == 0 && shown == "loop 1: 1 bar", "Metronome + plus after slot 4 wraps to slot 1");
    // Parameters: presses as a 3-bit count, the first block after a reset is the baseline.
    live_input::Parameters p = {};
    p.choices[0] = 0; p.choices[1] = 2; p.choices[2] = 15; p.choices[3] = 15; p.choices[4] = 2; p.choices[5] = 0; p.choices[6] = 1;
    p.transport = Transport{1200, 0, false};
    p.presses = 9;
    X::looper::reset_input();
    X::looper::prepare_input(p);
    i32 buf[128] = {};
    X::looper::process_input(buf);
    EXPECT(X::looper::engine.slot(0).state() == Slot::kEmpty, "a stale press count never replays");
    p.presses = 10;
    X::looper::prepare_input(p);
    X::looper::process_input(buf);
    fake::run(true);
    EXPECT(X::looper::engine.slot(0).state() == Slot::kArmed, "a new press arms slot 1");
    p.choices[0] = 3; p.choices[1] = 5;
    p.presses = 11;
    X::looper::prepare_input(p);
    EXPECT(X::looper::engine.slot(3).state() == Slot::kArmed && X::looper::engine.slot(3).bars_setting == 16, "slot 4 at 16 bars");
    static_assert(opxy::live_input::valid_controls(X::looper::input_controls), "controls fit");
}

void test_long_run() {
    static E e;
    Sim sim(e);
    std::mt19937 rng(424);
    sim.s = ::looper::defaults();
    sim.playing = true;
    const long long blocks = 10LL * 60 * R / B;
    const auto t0 = std::chrono::steady_clock::now();
    u32 presses = 0;
    for (long long b = 0; b < blocks; ++b) {
        const u32 r = rng() % 1000;
        if (r < 3) { sim.pending = 1; sim.held = true; ++presses; }
        else if (r < 40) sim.held = false;
        if (rng() % 3000 == 0) sim.s.slot = rng() % 4;
        if (rng() % 3000 == 0) sim.s.bars = 1u << (rng() % 5);
        if (rng() % 20000 == 0) { sim.playing = !sim.playing; if (sim.playing) sim.play_frames = 0; }
        if (rng() % 30000 == 0) sim.bpm = 800 + rng() % 1200;
        if (rng() % 40000 == 0) e.reset();
        fake::delay = rng() % 50 == 0 ? rng() % 800 : fake::delay;
        sim.step();
        u32 held = 0;
        for (u32 i = 0; i < 4; ++i) held += e.slot(i).mem_bytes;
        if (e.held_bytes() > ::looper::arena_cap) { EXPECT(false, "never above the cap"); break; }
        (void)held;
    }
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / blocks;
    // Wind down: everything cleared gives every byte back.
    fake::delay = 0;
    sim.held = false;
    sim.playing = true;
    sim.run(0.5);
    for (u32 i = 0; i < 4; ++i) {
        sim.s.slot = i;
        sim.step();
        for (int k = 0; k < 3 && e.slot(i).state() != Slot::kEmpty; ++k) {
            if (e.slot(i).state() == Slot::kLoop) { sim.double_press(); sim.run(0.6); sim.hold(); sim.run(0.3); }
            else { sim.press(); sim.run(0.6); }
        }
    }
    sim.run(0.5);
    bool empty = true;
    for (u32 i = 0; i < 4; ++i) empty = empty && e.slot(i).state() == Slot::kEmpty;
    EXPECT(empty, "every slot clears");
    EXPECT(fake::mine() == 0 && e.held_bytes() == 0, "no memory leaks after 10 min of random use");
    std::printf("long run: %lld blocks (10 min), %u presses, random slots, bars, transport, tempo, resets and worker delays; %.0f ns per block on the host\n",
                blocks, presses, ns);
}

void test_steady_equivalence() {
    // Two engines, the same random use for 3 minutes; one never takes the fast path.
    static E a, b;
    Sim sa(a), sb(b);
    sa.s = sb.s = ::looper::defaults();
    sa.s.decay = sb.s.decay = 31130;   // 95%
    sa.playing = sb.playing = true;
    std::mt19937 rng(99);
    bool same = true;
    const long long blocks = 3LL * 60 * R / B;
    for (long long k = 0; k < blocks && same; ++k) {
        const u32 r = rng() % 1000;
        if (r < 4) { sa.pending = sb.pending = 1; sa.held = sb.held = true; }
        else if (r < 40) sa.held = sb.held = false;
        if (rng() % 2000 == 0) sa.s.slot = sb.s.slot = rng() % 4;
        if (rng() % 2000 == 0) sa.s.bars = sb.s.bars = 1u << (rng() % 4);
        if (rng() % 3000 == 0) sa.s.level = sb.s.level = rng() % 32769;
        ::looper::Slot::steady_enabled = true;
        sa.step();
        ::looper::Slot::steady_enabled = false;
        sb.step();
        same = std::memcmp(sa.out, sb.out, sizeof sa.out) == 0;
    }
    ::looper::Slot::steady_enabled = true;
    u32 loops = 0;
    for (u32 i = 0; i < 4; ++i) loops += a.slot(i).state() == Slot::kLoop;
    EXPECT(same && loops, "the fast path sounds exactly like the general path");
}

// The SDK's CPU reference (tooling/cpu.py): a table oscillator through a one-pole
// low-pass, about 590 Blackfin instructions a block. Timing it in the same run makes
// the estimate about the same on any computer.
double reference_ns() {
    static opxy::i32 table[256], output[64];
    for (int i = 0; i < 256; ++i) table[i] = (i < 128 ? i : 255 - i) * 16777216 - 1073741824;
    opxy::u32 phase = 0;
    opxy::i32 low = 0;
    volatile opxy::u32 sink = 0;   // unsigned: the sum may wrap
    double best = 1e30;
    for (int run = 0; run < 7; ++run) {
        const auto begin = std::chrono::steady_clock::now();
        for (int block = 0; block < 20000; ++block) {
            for (int i = 0; i < 64; ++i) {
                phase += 42852281u;
                low += (table[phase >> 24] - low) >> 4;
                output[i] = low;
            }
            sink = sink + static_cast<opxy::u32>(output[block & 63]);
        }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
        if (ns < best) best = ns;
    }
    return best / 20000;
}

void test_cpu() {
    static E e;
    Sim sim(e);
    sim.s = ::looper::defaults();
    sim.playing = true;
    const u32 bars[4] = {16, 8, 4, 2};
    for (u32 i = 0; i < 4; ++i) { sim.select(i, bars[i]); sim.press(); }
    sim.until([](const Sim& s) { return s.e.slot(0).state() == Slot::kLoop; }, 80);
    for (u32 i = 0; i < 4; ++i) { sim.select(i, bars[i]); sim.press(); }   // all four overdubbing
    sim.run(3);   // the tentative layers commit
    for (u32 i = 0; i < 4; ++i) EXPECT(e.slot(i).mode() == Slot::kDub && !e.slot(i).busy(), "four slots overdubbing");
    // The engine alone: prepare and process, the input copied in each block.
    static i32 src[128], buf[128];
    for (u32 i = 0; i < 128; ++i) src[i] = vl(i) * 128;
    const Transport t0 = {1200, sim.ticks(), true};
    const Button none = {0, false, false, 0};
    volatile u32 sink = 0;
    double best = 1e30;
    for (int run = 0; run < 5; ++run) {
        const u32 n = 4000;
        Transport t = t0;
        const auto begin = std::chrono::steady_clock::now();
        for (u32 b = 0; b < n; ++b) {
            t.ticks96 = t0.ticks96 + static_cast<u32>(b * 64ull * 1200 * 96 / (600 * 44100));
            e.prepare(sim.s, t, none);
            std::memcpy(buf, src, sizeof buf);
            e.process(buf);
            sink = sink + static_cast<u32>(buf[b & 127]);
        }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count() / n;
        if (ns < best) best = ns;
    }
    const double ref = reference_ns();
    std::printf("CPU estimate (host-timed, as sdk.py's): four slots overdubbing with dry and limiter, about %.0f Blackfin instructions per block "
                "(%.0f ns against the reference's %.1f ns); the audio block is 580,352 cycles, so about %.1f %%\n",
                best / ref * 590, best, ref, best / ref * 590 / 5803.52);
    // The heaviest single steps: a late take's catch-up (8192 frames), a commit (4096), an undo swap (2048).
    std::printf("bounded extra work in one block: catch-up 8192 frame copies, commit 4096 copies, undo swap 2048 swaps\n");
    // A save of the 16-bar slot while all four overdub: the blocks that copy it.
    card_reset();
    Transport t = t0;
    u32 b = 0;
    const Button ask = {0, false, true, 1};
    sim.s.slot = 0; sim.s.bars = 16;
    e.prepare(sim.s, t, ask);
    fake::run(true);
    std::vector<double> copy_times;
    u32 copy_blocks = 0;
    for (; b < 100000 && e.saving(); ++b) {
        t.ticks96 = t0.ticks96 + static_cast<u32>(b * 64ull * 1200 * 96 / (600 * 44100));
        const bool copying = e.save_phase() == E::save_copy_phase;
        const auto begin = std::chrono::steady_clock::now();
        e.prepare(sim.s, t, none);
        std::memcpy(buf, src, sizeof buf);
        e.process(buf);
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
        if (copying) { copy_times.push_back(ns); ++copy_blocks; }
        fake::run(true);
    }
    // The clock here starts again from t0, so the loops resync once at the start; after that it is steady.
    EXPECT(e.save_restarts_seen() <= 1, "the save copy restarts at most for the one resync");
    EXPECT(copy_blocks && !e.saving() && wav_frames("/fat32/samples/user/looper/loop-1-16bars-120bpm-001.wav") == 1411200, "a 16-bar save while four loops overdub");
    std::sort(copy_times.begin(), copy_times.end());
    const double median = copy_times.empty() ? 0 : copy_times[copy_times.size() / 2];
    const double extra = median > best ? (median - best) / ref * 590 : 0;
    std::printf("save copy: %u blocks (%.2f s) for 16 bars at 120 BPM while four loops overdub; the copy adds about %.0f Blackfin "
                "instructions to a block (median, host-timed), about %.1f %% of it; the card writes run on the worker\n",
                copy_blocks, copy_blocks * 64.0 / 44100, extra, extra / 5803.52);
}

// ---------------------------------------------------------------- saving (003b)
const std::string kFolder = "/fat32/samples/user/looper/";
void card_reset(bool with_folder) {
    fake::files.clear();
    fake::folders = {{"/fat32", true}, {"/fat32/samples", true}};
    if (with_folder) { fake::folders["/fat32/samples/user"] = true; fake::folders["/fat32/samples/user/looper"] = true; }
    fake::card_bytes = 1u << 30;
}
u32 le(const std::vector<unsigned char>& d, size_t at, u32 bytes) {
    u32 v = 0;
    for (u32 i = 0; i < bytes; ++i) v |= static_cast<u32>(d[at + i]) << (8 * i);
    return v;
}
std::string text_of(const std::string& path) {
    if (!fake::files.count(path)) return "";
    const auto& d = fake::files[path];
    return std::string(d.begin(), d.end());
}
// Header checks for a stereo 16-bit 44.1 kHz PCM WAV; returns its frames, or -1.
long long wav_frames(const std::string& path) {
    if (!fake::files.count(path)) return -1;
    const auto& d = fake::files[path];
    if (d.size() < 44) return -1;
    const bool ok = std::memcmp(d.data(), "RIFF", 4) == 0 && le(d, 4, 4) == d.size() - 8 &&
                    std::memcmp(d.data() + 8, "WAVEfmt ", 8) == 0 && le(d, 16, 4) == 16 && le(d, 20, 2) == 1 &&
                    le(d, 22, 2) == 2 && le(d, 24, 4) == 44100 && le(d, 28, 4) == 176400 && le(d, 32, 2) == 4 &&
                    le(d, 34, 2) == 16 && std::memcmp(d.data() + 36, "data", 4) == 0 && le(d, 40, 4) == d.size() - 44;
    return ok ? static_cast<long long>(le(d, 40, 4) / 4) : -1;
}
u32 wav_frame(const std::string& path, u32 k) { return le(fake::files[path], 44 + 4 * k, 4); }
bool no_temporaries() { return !fake::files.count(kFolder + ".save.tmp") && !fake::files.count(kFolder + ".result.tmp"); }
// Asks for a save of the selected slot on the next block, then runs until it's answered.
std::string save_now(Sim& sim, double max_seconds = 30) {
    sim.save_bit ^= 1u;
    fake::files.erase(kFolder + ".result-" + std::to_string(sim.save_bit));   // the GUI's prepare job
    sim.save = true;
    sim.step();
    sim.until([](const Sim& s) { return !s.e.saving(); }, max_seconds);
    return text_of(kFolder + ".result-" + std::to_string(sim.save_bit));
}
bool record(Sim& sim, u32 slot, u32 bars) {
    sim.select(slot, bars);
    sim.press();
    static u32 which;
    which = slot;
    sim.until([](const Sim& s) { return s.e.slot(which).state() == Slot::kLoop; }, 120);
    sim.run(0.1);
    return sim.e.slot(slot).state() == Slot::kLoop;
}

void test_save_wav() {
    static E e;
    Sim sim(e);
    card_reset();
    sim.playing = true;
    EXPECT(record(sim, 0, 4), "a 4-bar loop to save");
    const long long S = locate_start(sim, 0);
    const u32 L = e.slot(0).length();
    const u32 before = fake::mine();
    sim.capture = true;
    const std::string said = save_now(sim);
    const std::string path = kFolder + "loop-1-4bars-120bpm-001.wav";
    EXPECT(said == "saved loop-1-4bars-120bpm-001", "the answer names the file");
    EXPECT(wav_frames(path) == 352800 && L == 352800, "header: stereo, 16-bit, 44.1 kHz PCM, exactly 4 bars at 120 BPM (352,800 frames)");
    bool same = sim.expect_copy.size() == L;
    for (u32 k = 0; k < L && same; ++k) same = wav_frame(path, k) == sim.expect_copy[k];
    EXPECT(same, "the file is the loop, frame for frame, from its first bar line");
    bool level = true;
    for (u32 k = ::looper::fade; k < L && level; ++k) level = wav_frame(path, k) == in_pair(S + k);
    EXPECT(level, "levels: each frame is the input's 16 bits (Aux full scale is 0 dBFS), left and right");
    EXPECT(no_temporaries(), "no temporary file is left");
    EXPECT(fake::mine() == before, "the copy's memory goes back to the pool");
    EXPECT(e.slot(0).state() == Slot::kLoop && e.slot(0).mode() == Slot::kPlay, "the loop plays on");
    // Again: the next number. A file already there is never overwritten.
    EXPECT(save_now(sim) == "saved loop-1-4bars-120bpm-002" && wav_frames(kFolder + "loop-1-4bars-120bpm-002.wav") == 352800, "a second save is 002");
    fake::files[kFolder + "loop-1-4bars-120bpm-003.wav"] = {'m', 'i', 'n', 'e'};
    EXPECT(save_now(sim) == "saved loop-1-4bars-120bpm-004", "a name already taken is skipped");
    EXPECT(text_of(kFolder + "loop-1-4bars-120bpm-003.wav") == "mine", "the existing file is untouched");
    // Clearing right after a save leaves the file whole.
    sim.save_bit ^= 1u; sim.save = true; sim.step();
    sim.until([](const Sim& s) { return s.e.save_phase() > E::save_copy_phase; }, 5);
    sim.double_press(); sim.run(0.6); sim.hold(); sim.run(0.5);
    sim.until([](const Sim& s) { return !s.e.saving(); }, 10);
    EXPECT(e.slot(0).state() == Slot::kEmpty && wav_frames(kFolder + "loop-1-4bars-120bpm-005.wav") == 352800,
           "a loop cleared while its file is written still saves whole");
    sim.run(0.5);
    EXPECT(fake::mine() == 0, "and every byte goes back");
}

void test_save_during_overdub() {
    static E e;
    Sim sim(e);
    card_reset();
    sim.playing = true;
    sim.s.decay = 31130;
    EXPECT(record(sim, 0, 16), "a 16-bar loop");
    sim.press();   // overdub
    sim.run(2);
    EXPECT(e.slot(0).mode() == Slot::kDub, "overdubbing");
    sim.capture = true;
    const std::string said = save_now(sim);
    const std::string path = kFolder + "loop-1-16bars-120bpm-001.wav";
    const u32 L = e.slot(0).length();
    bool same = wav_frames(path) == L && sim.expect_copy.size() == L;
    for (u32 k = 0; k < L && same; ++k) same = wav_frame(path, k) == sim.expect_copy[k];
    bool changed = false;
    for (u32 k = 0; k < L && !changed; ++k) changed = e.slot(0).sample(k) != sim.expect_copy[k];
    EXPECT(said == "saved loop-1-16bars-120bpm-001" && same, "saving while overdubbing writes the loop as it was at the press, whole");
    EXPECT(changed, "while the overdub carried on into the loop");
    EXPECT(e.slot(0).mode() == Slot::kDub, "the overdub never stopped");
    // A jump (the sequencer restarting) during the copy restarts the copy.
    sim.capture = true;
    sim.save_bit ^= 1u; sim.save = true; sim.step();
    sim.until([](const Sim& s) { return s.e.save_phase() == E::save_copy_phase && s.e.save_copied() > 0; }, 5);
    sim.playing = false; sim.step(); sim.playing = true; sim.play_frames = 0;
    sim.until([](const Sim& s) { return !s.e.saving(); }, 30);
    const std::string again = kFolder + "loop-1-16bars-120bpm-002.wav";
    same = wav_frames(again) == L;
    for (u32 k = 0; k < L && same; ++k) same = wav_frame(again, k) == sim.expect_copy[k];
    EXPECT(same && e.save_restarts_seen() >= 1, "a jump during the copy starts it again, and the file is still one moment of the loop");
}

void test_save_during_take() {
    static E e;
    Sim sim(e);
    card_reset();
    sim.playing = true;
    sim.select(1, 8);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(1).state() == Slot::kRecording; }, 10);
    sim.run(3);
    const std::string said = save_now(sim, 60);
    EXPECT(said == "saved loop-2-8bars-120bpm-001", "a save asked during the take waits for it, then saves");
    EXPECT(wav_frames(kFolder + "loop-2-8bars-120bpm-001.wav") == ::looper::bar_frames(8, 1200), "exactly 8 bars");
    // A take the sequencer's stop drops: nothing to save.
    sim.select(2, 4);
    sim.press();
    sim.until([](const Sim& s) { return s.e.slot(2).state() == Slot::kRecording; }, 10);
    sim.save_bit ^= 1u; sim.save = true; sim.step();
    sim.run(0.5);
    sim.playing = false;
    sim.until([](const Sim& s) { return !s.e.saving(); }, 5);
    EXPECT(text_of(kFolder + ".result-" + std::to_string(sim.save_bit)) == "loop 3: take dropped", "a dropped take says so");
}

void test_save_edges() {
    static E e;
    Sim sim(e);
    card_reset();
    sim.playing = true;
    sim.select(3, 2);
    EXPECT(save_now(sim) == "loop 4 is empty", "an empty loop says so");
    sim.playing = false;
    sim.press();   // armed, waiting for Play
    EXPECT(e.slot(3).state() == Slot::kArmed && save_now(sim, 0.1) == "loop 4 is empty", "an armed loop is still empty");
    sim.press();   // cancel
    sim.playing = true; sim.play_frames = 0;
    EXPECT(record(sim, 0, 2), "a loop");
    const u32 held = fake::mine();
    // The card is full: nothing is left behind and the memory comes back.
    fake::card_bytes = fake::used() + 100000;
    EXPECT(save_now(sim) == "loop 1 not saved: card full?", "a full card says so");
    bool wavs = false;
    for (auto& f : fake::files) wavs = wavs || f.first.find("/loop-") != std::string::npos;
    EXPECT(no_temporaries() && !wavs && fake::mine() == held, "no half file, no temporary, no memory kept");
    fake::card_bytes = 1u << 30;
    // No folder (or a card that won't open a file).
    fake::folders.erase("/fat32/samples/user/looper");
    EXPECT(save_now(sim) == "", "without the folder there is no answer file either (the GUI gives up after 4 min)");
    fake::folders["/fat32/samples/user/looper"] = true;
    // No room in the sample pool for the copy.
    fake::base_in_use = 0x03f00000u - (8u << 20) - fake::mine();   // the pool is at its headroom
    EXPECT(save_now(sim) == "no memory to save loop 1", "no memory for the copy says so, and the loop plays on");
    EXPECT(e.slot(0).state() == Slot::kLoop, "the loop is untouched");
    fake::base_in_use = 4u << 20;
    // Cleared before the copy could start (the worker was slow).
    fake::delay = 4000;
    sim.save_bit ^= 1u; sim.save = true; sim.step();
    sim.double_press(); sim.run(0.6); sim.hold(); sim.run(0.3);
    fake::delay = 0;
    sim.until([](const Sim& s) { return !s.e.saving(); }, 10);
    // (004e: the slow worker reads the request first, so the save may find the slot already empty.)
    const std::string cleared = text_of(kFolder + ".result-" + std::to_string(sim.save_bit));
    EXPECT(cleared == "loop 1 cleared, not saved" || cleared == "loop 1 is empty", "a loop cleared before its copy says so");
    sim.run(0.5);
    EXPECT(fake::mine() == 0, "and gives every byte back");
    // Two saves asked back to back: the second waits its turn.
    EXPECT(record(sim, 0, 1), "a 1-bar loop");
    sim.save_bit ^= 1u; sim.save = true; sim.step();
    const u32 first = sim.save_bit;
    sim.save_bit ^= 1u; sim.save = true; sim.step();
    sim.until([](const Sim& s) { return !s.e.saving(); }, 10);
    EXPECT(text_of(kFolder + ".result-" + std::to_string(first)) == "saved loop-1-1bar-120bpm-001" &&
           text_of(kFolder + ".result-" + std::to_string(sim.save_bit)) == "saved loop-1-1bar-120bpm-002", "both saves are answered, in order");
    // A power cut at any moment: after every block of a save, the card holds either no
    // file under the final name or the whole file, never part of one.
    {
        const std::string name = kFolder + "loop-1-1bar-120bpm-003.wav";
        sim.save_bit ^= 1u; sim.save = true;
        bool whole_or_none = true, saw_temporary = false;
        for (int k = 0; k < 20000 && (k == 0 || e.saving()); ++k) {
            sim.step();
            saw_temporary = saw_temporary || fake::files.count(kFolder + ".save.tmp");
            if (fake::files.count(name) && wav_frames(name) != 88200) whole_or_none = false;
        }
        EXPECT(whole_or_none && saw_temporary && wav_frames(name) == 88200,
               "power cut at any block of a save: no half file under the final name (only .save.tmp)");
    }
    // 999 files of that name already: an error, and nothing is replaced.
    for (u32 k = 4; k <= 999; ++k) {
        char n[8]; std::snprintf(n, sizeof n, "%03u", k);
        fake::files[kFolder + "loop-1-1bar-120bpm-" + n + ".wav"] = {'m', 'i', 'n', 'e'};
    }
    EXPECT(save_now(sim, 60) == "loop 1 not saved: no file name" && text_of(kFolder + "loop-1-1bar-120bpm-999.wav") == "mine" &&
           no_temporaries(), "all 999 numbers taken: says so, replaces nothing");
    for (u32 k = 4; k <= 999; ++k) {
        char n[8]; std::snprintf(n, sizeof n, "%03u", k);
        fake::files.erase(kFolder + "loop-1-1bar-120bpm-" + n + ".wav");
    }
}

void test_save_names_and_lengths() {
    char n[64];
    ::looper::save_name(n, sizeof n, 0, 4, 1200, 1);
    EXPECT(std::string(n) == "loop-1-4bars-120bpm-001.wav", "name pattern");
    ::looper::save_name(n, sizeof n, 3, 1, 1205, 12);
    EXPECT(std::string(n) == "loop-4-1bar-120_5bpm-012.wav", "tenths of a BPM, and one bar");
    // Stock's MTP view shows samples/<a>/<b>/<name>.wav for names of these characters only.
    bool shown = true;
    for (const char* p = n; *p && *p != '.'; ++p)
        shown = shown && (std::isalnum(static_cast<unsigned char>(*p)) || std::strchr("_!+-@[] #$%&'()", *p));
    EXPECT(shown, "file names stay within what MTP lists");
    // Every tempo and length: the file is exactly the loop's bars.
    static E e;
    Sim sim(e);
    card_reset();
    sim.playing = true;
    const u32 tempos[4] = {777, 1205, 1500, 1800};
    bool exact = true;
    u32 saved = 0;
    for (u32 t = 0; t < 4; ++t) {
        sim.bpm = tempos[t];
        sim.playing = false; sim.step(); sim.playing = true; sim.play_frames = 0;
        for (u32 bars = 1; bars <= 2; bars *= 2) {
            if (!record(sim, 0, bars)) { exact = false; continue; }
            const std::string said = save_now(sim);
            char name[64];
            ::looper::save_name(name, sizeof name, 0, bars, tempos[t], 1);
            const long long want = (static_cast<long long>(bars) * 4 * 60 * 44100 * 10 * 2 + tempos[t]) / (2LL * tempos[t]);
            exact = exact && wav_frames(kFolder + name) == want && e.slot(0).length() == want;
            saved += said.compare(0, 6, "saved ") == 0;
            sim.double_press(); sim.run(0.6); sim.hold(); sim.run(0.3);
        }
    }
    EXPECT(exact && saved == 8, "at 77.7, 120.5, 150 and 180 BPM, 1 and 2 bars: each file is exactly its bars, rounded to the frame");
    sim.bpm = 1205;
    sim.playing = false; sim.step(); sim.playing = true; sim.play_frames = 0;
    EXPECT(record(sim, 0, 16), "16 bars at 120.5");
    EXPECT(save_now(sim) == "saved loop 1, no. 001", "a name too long for the popup gives the number instead");
}

// The GUI and the audio side together, through the extension's callbacks.
void test_save_gui_flow() {
    namespace X = opxy::extensions;
    namespace keys = opxy::extensions::keys;
    card_reset(false);   // the GUI makes the folder
    static std::string shown;
    struct Show { static void f(const char* t) { shown = t; } };
    const X::Actions actions(nullptr, &Show::f);
    live_input::Parameters p = {};
    p.choices[0] = 1; p.choices[1] = 1; p.choices[2] = 15; p.choices[3] = 15; p.choices[4] = 2; p.choices[5] = 0; p.choices[6] = 1;
    fake::rows[0] = 1;
    long long playing = 0;
    i32 buf[128];
    auto block = [&]() {
        X::looper::input_tick();
        p.transport = Transport{1200, static_cast<u32>(playing * 1200 * 96 / (600LL * 44100)), true};
        p.command = fake::command_bit;
        X::looper::prepare_input(p);
        for (u32 i = 0; i < 128; ++i) buf[i] = vl(playing + i / 2) * 128;
        X::looper::process_input(buf);
        playing += 64;
        fake::ms = static_cast<u32>(playing * 1000 / 44100);
        ++fake::block_no;
        fake::run();
    };
    p.presses = 3;   // the GUI's count carries on from the test before (a reset that soon keeps it)
    X::looper::reset_input();
    for (u32 k = 0; k < 10; ++k) block();
    p.presses = (p.presses + 1) & 7u;   // arm slot 2, one bar
    for (u32 k = 0; k < 2000 && X::looper::engine.slot(1).state() != Slot::kLoop; ++k) block();
    for (u32 k = 0; k < 100; ++k) block();
    EXPECT(X::looper::engine.slot(1).state() == Slot::kLoop, "slot 2 recorded through the extension");
    fake::popup.clear();
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    EXPECT(shown == "saving loops", "Metronome + minus: saving popup (004e: every loop)");
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    EXPECT(shown == "still saving, wait", "a second save while one runs is refused, with a popup");
    for (u32 k = 0; k < 40000 && fake::popup.empty(); ++k) block();   // (a 16-bar take from before runs out first)
    const std::string key = opxy::looper_project::shared().key;
    u32 filled = 0;
    for (u32 i = 0; i < 4; ++i) filled += X::looper::engine.slot(i).state() == Slot::kLoop;
    const std::string counted = "saved " + std::to_string(filled) + (filled == 1 ? " loop" : " loops");
    const std::string wav = kFolder + "new-2-1bar-120bpm-001.wav";
    EXPECT(fake::popup == counted && filled >= 2 && key.compare(0, 4, "new-") == 0, "done popup counts the loops; a new project gets a new- key");
    EXPECT(fake::folders.count("/fat32/samples/user/looper") && wav_frames(wav) == 88200 && fake::files.count(kFolder + "sets/" + key + ".set"),
           "the GUI made the folders; the WAV (named for the project) is exactly one bar, and the set is there");
    // Saved again, unchanged: the same file, nothing new written.
    fake::popup.clear();
    auto wavs = [] { size_t n = 0; for (auto& f : fake::files) n += f.first.size() > 4 && f.first.compare(f.first.size() - 4, 4, ".wav") == 0; return n; };
    const size_t files_before = wavs();
    p.choices[0] = 2; fake::rows[0] = 2;
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    for (u32 k = 0; k < 4000 && fake::popup.empty(); ++k) block();
    EXPECT(fake::popup == counted && wavs() == files_before && !fake::files.count(kFolder + "new-2-1bar-120bpm-002.wav"),
           "a save with nothing changed keeps the same WAV (whichever slot is selected)");
    // No answer (the audio side never ran): the GUI gives up after 10 minutes.
    fake::popup.clear();
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    for (u32 k = 0; k < 700 && fake::popup.empty(); ++k) { X::looper::input_tick(); fake::ms += 1000; fake::run(true); }
    EXPECT(fake::popup == "save: no answer, try again", "a save with no answer times out with a popup");
    // Let the audio side answer the abandoned request, then the GUI is free again.
    for (u32 k = 0; k < 200; ++k) block();
    fake::popup.clear();
    X::looper::queued_control(X::Context(), X::Control(keys::minus, true, true, false, 0, keys::metronome), actions);
    for (u32 k = 0; k < 4000 && fake::popup.empty(); ++k) block();
    EXPECT(fake::popup == counted, "after a timeout the next save works");
    EXPECT(fake::outside_calls == 0 && fake::pool_outside == 0, "no file or pool call outside a worker job (the audio block never waits)");
    if (X::looper::kDebug) {
    // 003c debug: the popups show what each side saw, in order.
    auto saw = [](const char* prefix) {
        for (auto& t : fake::debug_popups) if (t.compare(0, std::strlen(prefix), prefix) == 0) return true;
        return false;
    };
    for (u32 k = 0; k < 3000; ++k) block();   // let the queue drain (1.2 s a popup)
    EXPECT(saw("g: looper 003d debug on") && saw("a: got press") &&
           saw("a: L2 recording") && saw("a: L2 playing") && saw("a: mem ok") && saw("a: play 120.0 bpm") &&
           saw("a: worker job ran") && saw("a: in -"), "debug popups: GUI start, press, states, memory, transport, level (a press just after a bar line records at once, so no armed line)");
    }

}
}


// 003d: the device's case. The audio side's own transport says stopped, with no
// tempo, forever; the GUI sees play, the tempo and its tick word, and sends them
// as side frames. Bars, arming, the take and the loop follow the GUI's clock.
void test_gui_transport() {
    namespace X = opxy::extensions;
    using Eng = decltype(X::looper::engine);
    fake::run(true);
    new (&X::looper::engine) Eng();   // a fresh engine (the old one's pool blocks are left to the fake)
    live_input::Parameters p = {};
    p.choices[0] = 0; p.choices[1] = 2; p.choices[2] = 15; p.choices[3] = 15; p.choices[4] = 2; p.choices[5] = 0; p.choices[6] = 1;
    fake::rows[0] = 0;
    fake::gui_bpm = 900; fake::gui_playing = false; fake::gui_ticks = 0; fake::side_on = false;
    const u32 ms0 = fake::ms + 100000;
    long long frames = 0, play_frame = -1;
    double gui_speed = 1.0;   // the sequencer's clock against the audio clock
    std::set<std::string> seen;
    std::vector<opxy::u32> queue;   // side frames reach the audio role one block later
    opxy::u32 in_flight = 0;
    bool sound = false;
    i32 buf[128];
    double peak_after = 0;
    auto gui_ticks_now = [&]() -> long long {
        return play_frame < 0 ? 0 : static_cast<long long>((frames - play_frame) * gui_speed * 900 * 96 / (600.0 * 44100));
    };
    u32 gui_every = 3, k_gui = 0;
    auto block = [&]() {
        fake::ms = ms0 + static_cast<u32>(frames * 1000 / 44100);
        if (++k_gui % gui_every == 0) {   // a GUI tick every few blocks; stock's tick word moves only then
            fake::gui_ticks = static_cast<u32>(gui_ticks_now());
            fake::gui_publish();
            X::looper::input_tick();
        }
        p.side = in_flight;
        in_flight = fake::side_on ? 0x80000000u | fake::side_value : 0;
        p.transport = Transport{0, 0, false};   // the audio board's view on the device
        p.command = fake::command_bit;
        X::looper::prepare_input(p);
        for (u32 i = 0; i < 128; ++i) buf[i] = sound ? vl(frames + i / 2) * 128 : 0;
        X::looper::process_input(buf);
        if (!sound) for (u32 i = 0; i < 128; ++i) peak_after = std::max(peak_after, std::fabs(static_cast<double>(buf[i])));
        for (u32 i = 0; i < X::looper::kRing; ++i) if (X::looper::ring_seq[i]) seen.insert(X::looper::ring_text[i]);
        frames += 64;
        ++fake::block_no;
        fake::run();
    };
    auto has = [&](const char* prefix) {
        for (auto& t : seen) if (t.compare(0, std::strlen(prefix), prefix) == 0) return true;
        return false;
    };
    X::looper::reset_input();
    for (u32 k = 0; k < 200; ++k) block();
    EXPECT(!X::looper::engine.playing(), "stopped: the looper is stopped");
    // Play. Within a few GUI ticks the audio side plays at the GUI's tempo.
    fake::gui_playing = true; play_frame = frames;
    u32 waited = 0;
    while (!X::looper::engine.playing() && waited < 100) { block(); ++waited; }
    EXPECT(X::looper::engine.playing() && waited < 20, "Play on the GUI reaches the audio side within 20 blocks");
    EXPECT(!X::looper::kDebug || (has("a: play 90.0 bpm (from gui)") && has("a: gui transport on")), "popup: play 90.0 bpm (from gui)");
    // Arm in bar 1, a 2 bar loop: the take starts on bar 3's line (bars 1-2, 3-4, ... from play start).
    for (u32 k = 0; k < 1000; ++k) block();
    p.presses = (p.presses + 1) & 7u; p.held = 1;
    for (u32 k = 0; k < 60; ++k) block();
    p.held = 0;
    EXPECT(X::looper::engine.slot(0).state() == Slot::kArmed, "a press while playing arms loop 1");
    long long rec_ticks = -1;
    for (u32 k = 0; k < 6000 && X::looper::engine.slot(0).state() != Slot::kRecording; ++k) block();
    rec_ticks = gui_ticks_now();
    EXPECT(X::looper::engine.slot(0).state() == Slot::kRecording, "the take starts");
    EXPECT(rec_ticks >= 768 && rec_ticks <= 768 + 6, "on the GUI's bar 3 line (within 6 ticks)");
    EXPECT(!X::looper::kDebug || (has("a: bar line 2 (armed)") && has("a: bar line 3 (armed)")), "popup: a bar line every bar while armed");
    sound = true;
    for (u32 k = 0; k < 6000 && X::looper::engine.slot(0).state() == Slot::kRecording; ++k) block();
    sound = false;
    const long long end_ticks = gui_ticks_now();
    EXPECT(X::looper::engine.slot(0).state() == Slot::kLoop, "after two bars it loops");
    EXPECT(end_ticks >= 1536 && end_ticks <= 1536 + 6, "the take ends on bar 5's line");
    EXPECT(X::looper::engine.slot(0).length() == ::looper::bar_frames(2, 900), "the loop is exactly 2 bars at 90 BPM");
    peak_after = 0;
    for (u32 k = 0; k < 2000; ++k) block();
    EXPECT(peak_after > 100000, "the loop is heard with the input silent");
    EXPECT(!X::looper::kDebug || (has("a: L1 recording") && has("a: L1 playing")), "popups: L1 recording, L1 playing");
    // The sequencer's clock 0.2 % fast: the audio side's bar lines stay with the GUI's.
    gui_speed = 1.002;
    long long worst = 0;
    u32 prev_bar = X::looper::engine.bar_count();
    for (u32 k = 0; k < 30000; ++k) {
        block();
        if (X::looper::engine.bar_count() != prev_bar) {
            prev_bar = X::looper::engine.bar_count();
            const long long t = gui_ticks_now() % 384, e = t > 192 ? 384 - t : t;
            worst = std::max(worst, e);
        }
    }
    EXPECT(worst <= 10, "a fast sequencer clock: bar lines stay within 10 ticks of the GUI's");
    std::printf("gui transport: worst bar line offset %lld ticks with the GUI 0.2 %% fast; %u side frames\n", worst, fake::sides);
    // Stop on the GUI: the audio side stops.
    fake::gui_playing = false;
    for (u32 k = 0; k < 40; ++k) block();
    EXPECT(!X::looper::engine.playing(), "Stop on the GUI stops the audio side");
    EXPECT(!X::looper::kDebug || has("a: stop (from gui)"), "popup: stop (from gui)");
    // A GUI tick word that never moves: the audio side counts the bars itself.
    gui_speed = 0;
    fake::gui_playing = true; play_frame = frames;
    for (u32 k = 0; k < 40; ++k) block();
    const u32 bars0 = X::looper::engine.bar_count();
    for (u32 k = 0; k < 6000; ++k) block();
    EXPECT(X::looper::engine.playing() && X::looper::engine.bar_count() >= bars0 + 2, "a frozen GUI tick word: the bar clock runs from the tempo");
    EXPECT(!X::looper::kDebug || has("a: gui ticks frozen, own clock"), "popup: gui ticks frozen");
    fake::gui_playing = false;
    for (u32 k = 0; k < 40; ++k) block();
    if (!X::looper::kDebug) {   // 003e: the release build shows and writes nothing from the readout
        bool dbg_file = false;
        for (auto& f : fake::files) if (f.first.find("looper-debug") != std::string::npos) dbg_file = true;
        for (auto& f : fake::folders) if (f.first.find("looper-debug") != std::string::npos) dbg_file = true;
        EXPECT(!dbg_file && fake::debug_popups.empty() && seen.empty(), "debug off: no .dbg file or folder, no a:/g: popups, no events");
    }
}

#include "hardening.inc"
#include "card.inc"
#include "sets.inc"
#include "autosave.inc"
#include "controls.inc"
#include "turns.inc"
#include "sideframes.inc"

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    test_passthrough();
    test_take_on_grid();
    test_lengths_locked();
    test_sixteen_bars();
    test_grace();
    test_memory_latency();
    test_overdub_undo();
    test_transport();
    test_tempo_change();
    test_memory_limits();
    test_slots_and_settings();
    test_presses_during_take();
    test_reset_during_take();
    test_limiter_and_seam();
    test_extension_wiring();
    test_long_run();
    test_steady_equivalence();
    test_save_wav();
    test_save_during_overdub();
    test_save_during_take();
    test_save_edges();
    test_save_names_and_lengths();
    test_save_gui_flow();
    test_cpu();
    test_gui_transport();   // last: the GUI's transport stays on
    hard::run_all();   // 004c: device paths end to end
    card::run_all();   // 004d: the card route to the Looper screen
    sets::run_all();   // 004e: loop sets, saved and restored with the project
    autosave::run_all();   // 004f: autosave on a project switch, and the cleanup after saves
    controls::run();   // 004g: the Looper screen's engine-page loop controls
    turns::run();   // 004h: its turns, 1/2 bar, reverse, and the settings saved with the set
    sideframes::run();   // 001c: frames coded by the SDK itself; Play and presses reach the audio side
    EXPECT(fake::outside_calls == 0 && fake::pool_outside == 0, "every card and pool call ran in a worker job");
    std::printf("card calls: %u, all in worker jobs\n", fake::file_calls);
    std::printf("looper 004i: %d checks, %d failed\n", checks, failures);
    if (failures) return 1;
    std::printf("all passed\n");
    return 0;
}
