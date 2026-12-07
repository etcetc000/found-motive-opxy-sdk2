// 004d: the card route to the Looper screen, end to end through the extension: the
// audio side's state record, the GUI's reads into looper_mirror::gui(), lost jobs,
// torn or foreign files, and the record going quiet when Aux 5 stops.
namespace card {
namespace X = opxy::extensions;
namespace m = opxy::looper_mirror;
const char* const kPath = "/fat32/samples/user/looper/.state";
void reset_card() {
    X::looper::card_pending = X::looper::card_made = X::looper::card_reading = X::looper::card_read_done = false;
    X::looper::card_make_posted = X::looper::gui_was_playing = false;
    X::looper::card_blocks = X::looper::card_posted = X::looper::card_written = X::looper::card_seq = 0;
    X::looper::card_seen_seq = X::looper::card_hits = X::looper::card_ticks = X::looper::gui_bar = 0;
    for (u32 i = 0; i < 5; ++i) X::looper::card_last[i] = X::looper::card_words_in[i] = 0;
    for (u32 i = 0; i < m::gui_words; ++i) m::gui()[i] = 0;
    fake::files.erase(kPath);
}
u32 word_at(u32 i) {
    const std::vector<unsigned char>& d = fake::files[kPath];
    u32 v = 0;
    std::memcpy(&v, d.data() + 4 * i, 4);
    return v;
}
void run_all() {
    hard::fresh();
    reset_card();
    hard::Gui g;
    g.blocks(200);
    EXPECT(fake::files.count(kPath) && fake::files[kPath].size() == 64, "004d card: the GUI makes a 64-byte state file at start");
    g.blocks(2200);
    u32 rec[16];
    for (u32 i = 0; i < 16; ++i) rec[i] = word_at(i);
    EXPECT(word_at(0) == X::looper::kCardMagic && word_at(1) >= 1 && word_at(8) == X::looper::card_check(rec),
           "004d card: the audio side writes a checked record");
    EXPECT(X::looper::card_hits >= 1 && m::gui()[0] != 0, "004d card: the GUI reads it and fills its copy");
    const u32 g0 = m::gui()[0];
    g.blocks(30);
    EXPECT(m::gui()[0] != g0, "004d card: word 0 moves while the record is fresh");
    // A 2-bar take and its loop: the GUI copy follows the audio side's slot word and bar.
    g.p.choices[1] = 2;
    g.play();
    g.blocks(100);
    g.press();
    EXPECT(g.until([&] { return (m::gui()[2] & 3u) == m::kArmed || (m::gui()[2] & 3u) == m::kRec; }, 800),
           "004d card: an armed or recording slot reaches the GUI copy within 200 blocks");
    g.sound = true;
    g.until([&] { return g.slot(0).state() == Slot::kLoop; }, 8000);
    g.sound = false;
    EXPECT(g.until([&] { return (m::gui()[2] & 3u) == m::kLoop; }, 800), "004d card: the loop reaches the GUI copy");
    bool same_bar = true, same_word = true;
    u32 samples = 0;
    for (u32 k = 0; k < 3000; ++k) {
        g.block();
        if (k % 50) continue;
        const volatile u32* a = m::mirror();
        const volatile u32* c = m::gui();
        same_word = same_word && a[2] == c[2];
        const u32 L = a[4], at = a[3];
        const u32 abar = L ? static_cast<u32>(static_cast<unsigned long long>(at) * 2 / L) : 0;
        const u32 cbar = c[4] ? c[3] * 2 / c[4] : 0;
        const u32 in_bar = c[3] % 384;
        if (in_bar > 24 && in_bar < 360) { same_bar = same_bar && abar == cbar; ++samples; }
    }
    EXPECT(same_word, "004d card: the GUI copy's slot word equals the audio side's");
    EXPECT(same_bar && samples > 20, "004d card: the GUI copy's playhead is in the same bar of the loop");
    EXPECT(((m::gui()[1] >> 1) & 3u) == 0 && (m::gui()[1] & 1u), "004d card: head word: playing, slot 1 selected");
    // Lost jobs: a dropped write and a dropped read are posted again.
    {
        std::vector<fake::Job> keep;
        u32 dropped = 0;
        fake::delay = 5;
        for (u32 k = 0; k < 4000 && dropped < 2; ++k) {
            keep.clear();
            for (auto& j : fake::queue)
                if (dropped < 2 && (j.f == X::looper::card_job || j.f == X::looper::read_card_job)) ++dropped; else keep.push_back(j);
            fake::queue = keep;
            g.block();
        }
        fake::delay = 0;
        const u32 hits = X::looper::card_hits;
        g.blocks(12000);
        EXPECT(dropped == 2 && X::looper::card_hits > hits, "004d card: lost write and read jobs are posted again");
    }
    // A torn or foreign record is ignored.
    {
        const u32 hits = X::looper::card_hits;
        fake::files[kPath][9 * 4] ^= 0;   // words past the check are not covered (no effect)
        X::looper::card_pending = true;   // hold the audio side's writes
        X::looper::card_posted = X::looper::card_blocks;
        fake::files[kPath][12] ^= 0xffu;  // slot 1 word
        g.blocks(400);
        EXPECT(X::looper::card_hits == hits, "004d card: a record failing its check is ignored");
        X::looper::card_pending = false;
    }
    // Aux 5 stops (no audio blocks): the record stops changing and the copy goes quiet.
    {
        const u32 c0 = m::gui()[0];
        for (u32 k = 0; k < 600 * 30; ++k) {   // GUI ticks only, 20 s
            fake::ms += 1;
            if (k % 30 == 0) { fake::gui_publish(); X::looper::input_tick(); fake::run(true); }
        }
        const u32 c1 = m::gui()[0];
        for (u32 k = 0; k < 100; ++k) { fake::ms += 20; X::looper::input_tick(); fake::run(true); }
        EXPECT(c1 != c0 && m::gui()[0] == c1, "004d card: with Aux 5 off the copy stops moving after 10 s (no link)");
        EXPECT(m::gui()[15] > 0, "004d card: the GUI tick counter runs");
    }
    // No card folder: no file, no crash, no reads of garbage.
    {
        hard::fresh();
        reset_card();
        fake::folders.erase("/fat32/samples/user/looper");
        fake::folders.erase("/fat32/samples/user");
        fake::folders.erase("/fat32/samples");
        hard::Gui h;
        h.blocks(3000);
        EXPECT(!fake::files.count(kPath) && X::looper::card_hits == 0 && m::gui()[0] == 0, "004d card: no card: nothing shown, nothing breaks");
        fake::folders["/fat32/samples"] = true;
        h.blocks(6000);
        EXPECT(fake::files.count(kPath) && X::looper::card_hits >= 1, "004d card: a card that appears later is used (make job posted again)");
    }
    fake::gui_playing = false;
}
}
